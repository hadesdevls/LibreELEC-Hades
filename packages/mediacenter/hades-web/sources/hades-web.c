/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * hades-web: the porter of the page for a phone. It answers browsers of the local network on the one port that systemd
 * opened (hades-web.socket), and hands what they send to the player (Kodi) through its local socket. It has no key of
 * any phone, and cannot read or make what goes by: who takes this program has a page and closed boxes.
 *
 * What it does is decided before the first browser is let in: the files of the page are read into memory, the one
 * connection to the player is opened, and the addresses of this system's own network cards are noted. From then on a
 * seccomp filter allows it to answer the connections that come and nothing else: no file, no socket or connection of
 * its own, no program. It asks for nothing that was not there when it began; when an address changes, the player goes
 * away or nobody has come for a while, it ends, and systemd starts it again when somebody comes.
 *
 * Who is answered: a browser on a network that a card of this system is on (not one of a virtual machine or a
 * container, not one that a router sends here from elsewhere), that names this system by its address or its name (a web
 * page of the Internet that has its own name point here does not), and that sends a box from this very page.
 *
 * With the player, in packets (xbmc/network/hadesweb/Channel.h): a byte that says what it is, the number of the
 * exchange (4, little endian), the rest.
 */
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <ifaddrs.h>
#include <linux/netlink.h>
#include <linux/rtnetlink.h>
#include <microhttpd.h>
#include <net/if.h>
#include <netinet/in.h>
#include <poll.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/prctl.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <sys/un.h>
#include <time.h>
#include <unistd.h>
#ifndef HADES_WEB_TEST_NO_FILTER /* (the sanitizers of a test need more system calls) */
#include <seccomp.h>
#endif

#define KODI_SOCKET "/run/hades-web/kodi.sock"
#define PAGE_FOLDER "/usr/share/hades-web"
#define MOST_CONNECTIONS 32
#define MOST_OF_AN_ADDRESS 8
#define MOST_BODY 4096
#define MOST_PACKET (64 * 1024)
#define MOST_WAITING (256 * 1024) /* of a stream whose browser does not take it */
#define SECONDS_FOR_A_REQUEST 15
#define SECONDS_WITH_NOBODY 300
#define BOX_TYPE "application/x-hades-box"

enum { CALL = 1, STREAM = 2, GONE = 3 };
enum { REPLY = 1, PART = 2, END = 3 };

/* The whole of the page, as the folder of the image had it when this began: nothing else has a name here */
#define MOST_FILES 160
#define MOST_OF_A_FILE (4 * 1024 * 1024)
#define MOST_OF_THE_PAGE (12 * 1024 * 1024)
static struct file
{
  char path[96];
  const char* type;
  char* data;
  size_t size;
  char tag[24];
} g_files[MOST_FILES];
static size_t g_fileCount;
static size_t g_pageSize;

struct net
{
  in_addr_t address;
  in_addr_t mask;
};
static struct net g_nets[32];
static size_t g_netCount;

struct request
{
  struct request* next;
  struct MHD_Connection* connection;
  int fd;
  int kind; /* 0: a file; CALL, STREAM */
  uint32_t exchange; /* 0: not handed to the player yet, or it is done with it */
  bool suspended;
  bool gone; /* the browser closed its end */
  bool refuse; /* the body is too long */
  bool answered; /* the player's whole answer is in data */
  bool parts; /* the player answers in parts */
  bool ended;
  unsigned char body[MOST_BODY];
  size_t bodySize;
  unsigned char* data;
  size_t size, room;
};
static struct request* g_requests;
static uint32_t g_exchange;
static int g_kodi = -1;
static int g_routes = -1;
static char g_host[256];
static int g_connections;
static bool g_stop;

static void say(const char* format, ...)
{
  char line[256];
  va_list args;
  va_start(args, format);
  int size = vsnprintf(line, sizeof line - 1, format, args);
  va_end(args);
  if (size < 0)
    return;
  if (size > (int)sizeof line - 2)
    size = (int)sizeof line - 2;
  line[size++] = '\n';
  if (write(STDERR_FILENO, line, (size_t)size) < 0)
    return;
}

/* ------------------------------------------------------------------------------------------- before anybody comes */

static const char* type_of(const char* name)
{
  static const char* const TYPES[][2] = {
      {".html", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"}, {".js", "text/javascript; charset=utf-8"},
      {".json", "application/json"},         {".svg", "image/svg+xml"},           {".ttf", "font/ttf"},
  };
  const char* end = strrchr(name, '.');
  for (size_t i = 0; end && i < sizeof(TYPES) / sizeof(TYPES[0]); ++i)
    if (strcmp(end, TYPES[i][0]) == 0)
      return TYPES[i][1];
  return NULL;
}

static bool read_file(const char* folder, const char* below, const char* name)
{
  struct file* f = &g_files[g_fileCount];
  char path[512];
  f->type = type_of(name);
  if (g_fileCount == MOST_FILES || !f->type || strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789_@.-") != strlen(name) ||
      snprintf(path, sizeof path, "%s%s%s", folder, below, name) >= (int)sizeof path ||
      snprintf(f->path, sizeof f->path, "%s%s", below, name) >= (int)sizeof f->path)
  {
    say("%s%s%s is not of a page", folder, below, name);
    return false;
  }
  if (strcmp(f->path, "/index.html") == 0)
    f->path[1] = 0;
  const int fd = open(path, O_RDONLY | O_CLOEXEC | O_NOFOLLOW);
  struct stat about;
  if (fd < 0 || fstat(fd, &about) != 0 || !S_ISREG(about.st_mode) || about.st_size > MOST_OF_A_FILE ||
      (g_pageSize += (size_t)about.st_size) > MOST_OF_THE_PAGE || !(f->data = malloc((size_t)about.st_size + 1)))
  {
    say("%s cannot be read: %s", path, strerror(errno));
    return false;
  }
  while (f->size < (size_t)about.st_size)
  {
    const ssize_t got = read(fd, f->data + f->size, (size_t)about.st_size - f->size);
    if (got <= 0)
      break;
    f->size += (size_t)got;
  }
  close(fd);
  if (f->size != (size_t)about.st_size)
    return false;
  uint64_t sum = 14695981039346656037u; /* FNV-1a: only to know whether a browser has this very file */
  for (size_t k = 0; k < f->size; ++k)
    sum = (sum ^ (unsigned char)f->data[k]) * 1099511628211u;
  snprintf(f->tag, sizeof f->tag, "\"%016llx\"", (unsigned long long)sum);
  ++g_fileCount;
  return true;
}

/* The files of the folder, and those of its folder of languages */
static bool read_page(const char* folder)
{
  static const char* const BELOW[] = {"/", "/lang/"};
  bool good = true;
  for (size_t i = 0; i < sizeof(BELOW) / sizeof(BELOW[0]); ++i)
  {
    char path[512];
    snprintf(path, sizeof path, "%s%s", folder, BELOW[i]);
    DIR* dir = opendir(path);
    if (!dir)
    {
      say("%s cannot be read: %s", path, strerror(errno));
      return false;
    }
    for (const struct dirent* entry; good && (entry = readdir(dir));)
      if (entry->d_name[0] != '.' && strcmp(entry->d_name, "lang") != 0)
        good = read_file(folder, BELOW[i], entry->d_name);
    closedir(dir);
  }
  return good;
}

/* A network card, or a bridge or a bond that has one: not what virtual machines, containers and tunnels are on */
static bool is_card(const char* name, int depth)
{
#ifdef HADES_WEB_TEST_CARD
  if (strncmp(name, HADES_WEB_TEST_CARD, strlen(HADES_WEB_TEST_CARD)) == 0)
    return true;
#endif
  char path[384];
  struct stat about;
  snprintf(path, sizeof path, "/sys/class/net/%s/device", name);
  if (stat(path, &about) == 0)
    return true;
  if (depth == 0)
    return false;
  snprintf(path, sizeof path, "/sys/class/net/%s", name);
  DIR* folder = opendir(path);
  bool card = false;
  for (struct dirent* entry; folder && !card && (entry = readdir(folder));)
    if (strncmp(entry->d_name, "lower_", 6) == 0)
      card = is_card(entry->d_name + 6, depth - 1);
  if (folder)
    closedir(folder);
  return card;
}

static bool read_networks(void)
{
  struct ifaddrs* all = NULL;
  if (getifaddrs(&all) != 0)
    return false;
  for (const struct ifaddrs* i = all; i && g_netCount < sizeof(g_nets) / sizeof(g_nets[0]); i = i->ifa_next)
  {
    if (!i->ifa_addr || i->ifa_addr->sa_family != AF_INET || !i->ifa_netmask || (i->ifa_flags & (IFF_LOOPBACK | IFF_POINTOPOINT)) ||
        !is_card(i->ifa_name, 3))
      continue;
    g_nets[g_netCount].address = ((const struct sockaddr_in*)(const void*)i->ifa_addr)->sin_addr.s_addr;
    g_nets[g_netCount].mask = ((const struct sockaddr_in*)(const void*)i->ifa_netmask)->sin_addr.s_addr;
    ++g_netCount;
  }
  freeifaddrs(all);
  return true;
}

/* Told by the kernel when an address comes or goes */
static bool watch_networks(void)
{
  g_routes = socket(AF_NETLINK, SOCK_RAW | SOCK_CLOEXEC | SOCK_NONBLOCK, NETLINK_ROUTE);
  struct sockaddr_nl address = {.nl_family = AF_NETLINK, .nl_groups = RTMGRP_IPV4_IFADDR};
  return g_routes >= 0 && bind(g_routes, (struct sockaddr*)&address, sizeof address) == 0;
}

static bool meet_kodi(const char* path)
{
  struct sockaddr_un address = {.sun_family = AF_UNIX};
  if (strlen(path) >= sizeof address.sun_path)
    return false;
  strcpy(address.sun_path, path);
  g_kodi = socket(AF_UNIX, SOCK_SEQPACKET | SOCK_CLOEXEC, 0);
  return g_kodi >= 0 && connect(g_kodi, (struct sockaddr*)&address, sizeof address) == 0 &&
         fcntl(g_kodi, F_SETFL, O_NONBLOCK) == 0;
}

/* Only what answering needs, from here to the end. What is not here ends the program at once. */
static bool confine(void)
{
  if (prctl(PR_SET_NO_NEW_PRIVS, 1, 0, 0, 0) != 0 || prctl(PR_SET_DUMPABLE, 0, 0, 0, 0) != 0)
    return false;
#ifndef HADES_WEB_TEST_NO_FILTER
  static const int ALLOWED[] = {
      SCMP_SYS(read), SCMP_SYS(write), SCMP_SYS(writev), SCMP_SYS(close), SCMP_SYS(poll), SCMP_SYS(ppoll),
      SCMP_SYS(epoll_wait), SCMP_SYS(epoll_pwait), SCMP_SYS(epoll_ctl), SCMP_SYS(accept4), SCMP_SYS(recvfrom),
      SCMP_SYS(recvmsg), SCMP_SYS(sendto), SCMP_SYS(sendmsg), SCMP_SYS(shutdown), SCMP_SYS(setsockopt),
      SCMP_SYS(getsockopt), SCMP_SYS(getsockname), SCMP_SYS(getpeername), SCMP_SYS(clock_gettime),
      SCMP_SYS(gettimeofday), SCMP_SYS(futex), SCMP_SYS(munmap), SCMP_SYS(mremap), SCMP_SYS(brk), SCMP_SYS(madvise),
      SCMP_SYS(getrandom), SCMP_SYS(rt_sigreturn), SCMP_SYS(rt_sigprocmask), SCMP_SYS(restart_syscall),
      SCMP_SYS(exit), SCMP_SYS(exit_group),
  };
  scmp_filter_ctx filter = seccomp_init(SCMP_ACT_KILL_PROCESS);
  bool good = filter != NULL;
  for (size_t i = 0; good && i < sizeof(ALLOWED) / sizeof(ALLOWED[0]); ++i)
    good = seccomp_rule_add(filter, SCMP_ACT_ALLOW, ALLOWED[i], 0) == 0;
  /* memory, but none that a program could run from */
  good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(mmap), 2, SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0),
                                  SCMP_A3(SCMP_CMP_MASKED_EQ, MAP_ANONYMOUS, MAP_ANONYMOUS)) == 0;
  good = good && seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(mprotect), 1,
                                  SCMP_A2(SCMP_CMP_MASKED_EQ, PROT_EXEC, 0)) == 0;
  /* the flags of what is open already */
  static const int FLAGS[] = {F_GETFL, F_SETFL, F_GETFD, F_SETFD};
  for (size_t i = 0; good && i < sizeof(FLAGS) / sizeof(FLAGS[0]); ++i)
    good = seccomp_rule_add(filter, SCMP_ACT_ALLOW, SCMP_SYS(fcntl), 1, SCMP_A1(SCMP_CMP_EQ, (scmp_datum_t)FLAGS[i], 0)) == 0;
  good = good && seccomp_load(filter) == 0;
  if (filter)
    seccomp_release(filter);
  return good;
#else
  return true;
#endif
}

/* ------------------------------------------------------------------------------------------- with the player */

static bool to_kodi(uint8_t kind, uint32_t exchange, const unsigned char* data, size_t size)
{
  unsigned char head[5] = {kind, (unsigned char)exchange, (unsigned char)(exchange >> 8), (unsigned char)(exchange >> 16),
                           (unsigned char)(exchange >> 24)};
  struct iovec parts[2] = {{head, sizeof head}, {(void*)(uintptr_t)data, size}};
  const struct msghdr message = {.msg_iov = parts, .msg_iovlen = size ? 2 : 1};
  return sendmsg(g_kodi, &message, MSG_NOSIGNAL) == (ssize_t)(sizeof head + size);
}

static void wake(struct request* r)
{
  if (r->suspended)
  {
    r->suspended = false;
    MHD_resume_connection(r->connection);
  }
}

static bool keep(struct request* r, const unsigned char* data, size_t size)
{
  if (r->size + size > MOST_WAITING)
    return false;
  if (r->size + size > r->room)
  {
    unsigned char* more = realloc(r->data, r->size + size);
    if (!more)
      return false;
    r->data = more;
    r->room = r->size + size;
  }
  if (size)
    memcpy(r->data + r->size, data, size);
  r->size += size;
  return true;
}

/* returns false when the player is gone */
static bool from_kodi(void)
{
  static unsigned char packet[MOST_PACKET + 256];
  for (;;)
  {
    const ssize_t got = recv(g_kodi, packet, sizeof packet, MSG_DONTWAIT);
    if (got < 0)
      return errno == EAGAIN || errno == EWOULDBLOCK || errno == EINTR;
    if (got == 0)
      return false;
    if (got < 5)
      continue;
    const uint32_t exchange = (uint32_t)packet[1] | (uint32_t)packet[2] << 8 | (uint32_t)packet[3] << 16 | (uint32_t)packet[4] << 24;
    struct request* r = g_requests;
    while (r && (r->exchange != exchange || !exchange))
      r = r->next;
    if (!r)
      continue; /* its browser went away */
    if (packet[0] == REPLY)
    {
      r->answered = !r->parts && keep(r, packet + 5, (size_t)got - 5);
      r->exchange = 0;
      r->ended = true;
    }
    else if (packet[0] == PART && r->kind == STREAM && !r->ended)
    {
      r->parts = true;
      if (!keep(r, packet + 5, (size_t)got - 5))
      {
        to_kodi(GONE, r->exchange, NULL, 0);
        r->exchange = 0;
        r->gone = true;
      }
    }
    else if (packet[0] == END)
    {
      r->exchange = 0;
      r->ended = true;
    }
    wake(r);
  }
}

/* ------------------------------------------------------------------------------------------- with the browsers */

static enum MHD_Result answer(struct MHD_Connection* connection, unsigned int status, struct MHD_Response* response)
{
  static const char* const HEADERS[][2] = {
      /* the page runs its own files and no other, talks to this address only, and is in no other page */
      {"Content-Security-Policy",
       "default-src 'none'; script-src 'self'; style-src 'self'; font-src 'self'; img-src 'self' blob:; connect-src 'self'; "
       "base-uri 'none'; form-action 'none'; frame-ancestors 'none'; require-trusted-types-for 'script'"},
      {"X-Content-Type-Options", "nosniff"},
      {"X-Frame-Options", "DENY"},
      {"Referrer-Policy", "no-referrer"},
      {"Cross-Origin-Resource-Policy", "same-origin"},
      {"Permissions-Policy", "camera=(), microphone=(), geolocation=()"},
  };
  if (!response)
    return MHD_NO;
  enum MHD_Result result = MHD_YES;
  for (size_t i = 0; i < sizeof(HEADERS) / sizeof(HEADERS[0]) && result == MHD_YES; ++i)
    result = MHD_add_response_header(response, HEADERS[i][0], HEADERS[i][1]);
  if (result == MHD_YES)
    result = MHD_queue_response(connection, status, response);
  MHD_destroy_response(response);
  return result;
}

static enum MHD_Result refuse(struct MHD_Connection* connection, unsigned int status)
{
  struct MHD_Response* response = MHD_create_response_from_buffer_static(0, "");
  if (response && status == MHD_HTTP_METHOD_NOT_ALLOWED)
    MHD_add_response_header(response, "Allow", "GET, HEAD, POST");
  if (response)
    MHD_add_response_header(response, "Connection", "close");
  return answer(connection, status, response);
}

/* A name of this system: the address that the browser came to, or its name in the local network, with the port or not */
static bool names_us(const char* host, const struct sockaddr_in* local)
{
  if (!host || strlen(host) > 300)
    return false;
  char address[INET_ADDRSTRLEN], port[8];
  if (!inet_ntop(AF_INET, &local->sin_addr, address, sizeof address))
    return false;
  snprintf(port, sizeof port, ":%u", (unsigned)ntohs(local->sin_port));
  const char* rest = NULL;
  const size_t own = strlen(g_host);
  if (strncmp(host, address, strlen(address)) == 0)
    rest = host + strlen(address);
  else if (own && strncasecmp(host, g_host, own) == 0)
  {
    rest = host + own;
    if (strncasecmp(rest, ".local", 6) == 0)
      rest += 6;
  }
  return rest && (strcmp(rest, port) == 0 || (*rest == '\0' && ntohs(local->sin_port) == 80));
}

static bool on_our_network(in_addr_t peer, in_addr_t local)
{
  for (size_t i = 0; i < g_netCount; ++i)
    if ((local == 0 || g_nets[i].address == local) && ((peer ^ g_nets[i].address) & g_nets[i].mask) == 0)
      return true;
  return false;
}

/* The box comes from this page, not from another one that is open in the same browser */
static bool from_this_page(struct MHD_Connection* connection, const char* host)
{
  const char* origin = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Origin");
  const char* site = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Sec-Fetch-Site");
  const char* type = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Content-Type");
  return origin && strncmp(origin, "http://", 7) == 0 && strcasecmp(origin + 7, host) == 0 &&
         (!site || strcmp(site, "same-origin") == 0) && type && strcmp(type, BOX_TYPE) == 0;
}

static enum MHD_Result give_file(struct MHD_Connection* connection, const struct file* f)
{
  const char* has = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "If-None-Match");
  const bool same = has && strcmp(has, f->tag) == 0;
  struct MHD_Response* response = MHD_create_response_from_buffer_static(same ? 0 : f->size, same ? "" : f->data);
  if (response)
  {
    MHD_add_response_header(response, "ETag", f->tag);
    MHD_add_response_header(response, "Cache-Control", "no-cache");
    if (!same)
      MHD_add_response_header(response, "Content-Type", f->type);
  }
  return answer(connection, same ? MHD_HTTP_NOT_MODIFIED : MHD_HTTP_OK, response);
}

static ssize_t give_parts(void* cls, uint64_t position, char* buffer, size_t most)
{
  struct request* r = cls;
  (void)position;
  if (r->gone)
    return MHD_CONTENT_READER_END_WITH_ERROR;
  if (r->size == 0)
  {
    if (r->ended)
      return MHD_CONTENT_READER_END_OF_STREAM;
    r->suspended = true;
    MHD_suspend_connection(r->connection);
    return 0;
  }
  const size_t now = r->size < most ? r->size : most;
  memcpy(buffer, r->data, now);
  r->size -= now;
  memmove(r->data, r->data + now, r->size);
  return (ssize_t)now;
}

static enum MHD_Result give_answer(struct request* r)
{
  if (r->gone)
    return MHD_NO;
  struct MHD_Response* response = NULL;
  if (r->answered)
    response = MHD_create_response_from_buffer_copy(r->size, r->data);
  else if (r->parts)
    response = MHD_create_response_from_callback(MHD_SIZE_UNKNOWN, MOST_PACKET, give_parts, r, NULL);
  else
    return refuse(r->connection, MHD_HTTP_BAD_GATEWAY);
  if (response)
  {
    MHD_add_response_header(response, "Content-Type", BOX_TYPE);
    MHD_add_response_header(response, "Cache-Control", "no-store");
  }
  return answer(r->connection, MHD_HTTP_OK, response);
}

static enum MHD_Result handle(void* cls, struct MHD_Connection* connection, const char* url, const char* method, const char* version,
                              const char* upload, size_t* uploadSize, void** state)
{
  (void)cls;
  (void)version;
  struct request* r = *state;
  if (r)
  {
    if (*uploadSize)
    {
      if (r->bodySize + *uploadSize > sizeof r->body)
        r->refuse = true;
      else
      {
        memcpy(r->body + r->bodySize, upload, *uploadSize);
        r->bodySize += *uploadSize;
      }
      *uploadSize = 0;
      return MHD_YES;
    }
    if (r->refuse)
      return refuse(connection, MHD_HTTP_CONTENT_TOO_LARGE);
    if (r->answered || r->parts || r->ended || r->gone)
      return give_answer(r);
    if (r->exchange)
      return MHD_NO; /* (it is not called while it waits) */
    if (++g_exchange == 0)
      ++g_exchange;
    r->exchange = g_exchange;
    if (!to_kodi((uint8_t)r->kind, r->exchange, r->body, r->bodySize))
    {
      r->exchange = 0;
      return refuse(connection, MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    r->suspended = true;
    MHD_suspend_connection(connection);
    return MHD_YES;
  }

  /* (each call may write over what the one before gave) */
  const union MHD_ConnectionInfo* about = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_CONNECTION_FD);
  const int fd = about ? about->connect_fd : -1;
  about = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_CLIENT_ADDRESS);
  const struct sockaddr* peer = about ? about->client_addr : NULL;
  struct sockaddr_in local = {0};
  socklen_t size = sizeof local;
  if (!peer || getsockname(fd, (struct sockaddr*)&local, &size) != 0 || local.sin_family != AF_INET || peer->sa_family != AF_INET ||
      !on_our_network(((const struct sockaddr_in*)(const void*)peer)->sin_addr.s_addr, local.sin_addr.s_addr))
    return MHD_NO;
  const char* host = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Host");
  if (!names_us(host, &local))
    return refuse(connection, MHD_HTTP_MISDIRECTED_REQUEST);

  if (strcmp(method, "GET") == 0 || strcmp(method, "HEAD") == 0)
  {
    for (size_t i = 0; i < g_fileCount; ++i)
      if (strcmp(url, g_files[i].path) == 0)
        return give_file(connection, &g_files[i]);
    return refuse(connection, MHD_HTTP_NOT_FOUND);
  }
  if (strcmp(method, "POST") != 0)
    return refuse(connection, MHD_HTTP_METHOD_NOT_ALLOWED);
  const int kind = strcmp(url, "/k") == 0 ? CALL : strcmp(url, "/s") == 0 ? STREAM : 0;
  if (!kind)
    return refuse(connection, MHD_HTTP_NOT_FOUND);
  if (!from_this_page(connection, host))
    return refuse(connection, MHD_HTTP_FORBIDDEN);
  r = calloc(1, sizeof *r);
  if (!r)
    return MHD_NO;
  r->kind = kind;
  r->connection = connection;
  r->fd = fd;
  r->next = g_requests;
  g_requests = r;
  *state = r;
  return MHD_YES;
}

static void completed(void* cls, struct MHD_Connection* connection, void** state, enum MHD_RequestTerminationCode why)
{
  (void)cls;
  (void)connection;
  (void)why;
  struct request* r = *state;
  if (!r)
    return;
  if (r->exchange)
    to_kodi(GONE, r->exchange, NULL, 0);
  for (struct request** at = &g_requests; *at; at = &(*at)->next)
    if (*at == r)
    {
      *at = r->next;
      break;
    }
  free(r->data);
  free(r);
  *state = NULL;
}

static enum MHD_Result welcome(void* cls, const struct sockaddr* address, socklen_t size)
{
  (void)cls;
  return size >= sizeof(struct sockaddr_in) && address->sa_family == AF_INET &&
                 on_our_network(((const struct sockaddr_in*)(const void*)address)->sin_addr.s_addr, 0)
             ? MHD_YES
             : MHD_NO;
}

static void count(void* cls, struct MHD_Connection* connection, void** state, enum MHD_ConnectionNotificationCode code)
{
  (void)cls;
  (void)connection;
  (void)state;
  g_connections += code == MHD_CONNECTION_NOTIFY_STARTED ? 1 : -1;
}

/* ------------------------------------------------------------------------------------------- */

/* An address that was not there came, or one that was there went: what is noted of the network cards is old */
static void look_at_networks(void)
{
  _Alignas(struct nlmsghdr) char buffer[8192];
  const ssize_t got = recv(g_routes, buffer, sizeof buffer, MSG_DONTWAIT);
  if (got < 0)
  {
    g_stop = errno != EAGAIN && errno != EINTR;
    return;
  }
  size_t left = (size_t)got;
  for (const struct nlmsghdr* m = (const void*)buffer; NLMSG_OK(m, left); m = NLMSG_NEXT(m, left))
  {
    if (m->nlmsg_type != RTM_NEWADDR && m->nlmsg_type != RTM_DELADDR)
      continue;
    const struct ifaddrmsg* about = NLMSG_DATA(m);
    size_t size = IFA_PAYLOAD(m);
    in_addr_t address = 0;
    for (const struct rtattr* a = IFA_RTA(about); RTA_OK(a, size); a = RTA_NEXT(a, size))
      if (a->rta_type == IFA_LOCAL && RTA_PAYLOAD(a) == sizeof address)
        memcpy(&address, RTA_DATA(a), sizeof address);
    bool known = false;
    for (size_t i = 0; i < g_netCount; ++i)
      known = known || g_nets[i].address == address;
    if (known != (m->nlmsg_type == RTM_NEWADDR))
      g_stop = true;
  }
}

static int64_t now_ms(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

static int serve(struct MHD_Daemon* daemon)
{
  const union MHD_DaemonInfo* epoll = MHD_get_daemon_info(daemon, MHD_DAEMON_INFO_EPOLL_FD);
  if (!epoll)
    return 1;
  int64_t alone = now_ms();
  while (!g_stop)
  {
    if (MHD_run(daemon) != MHD_YES)
      return 1;
    if (g_connections)
      alone = now_ms();
    const int64_t rest = alone + SECONDS_WITH_NOBODY * 1000 - now_ms();
    if (rest <= 0)
      return 0;
    struct pollfd fds[3 + MOST_CONNECTIONS] = {
        {g_kodi, POLLIN, 0}, {epoll->epoll_fd, POLLIN, 0}, {g_routes, POLLIN, 0}};
    nfds_t used = 3;
    /* (the library does not look at a browser that waits: whether it went away is seen here) */
    for (const struct request* r = g_requests; r && used < 3 + MOST_CONNECTIONS; r = r->next)
      if (r->suspended)
        fds[used++] = (struct pollfd){r->fd, POLLRDHUP, 0};
    MHD_UNSIGNED_LONG_LONG most = 0;
    int64_t wait = rest;
    if (MHD_get_timeout(daemon, &most) == MHD_YES && (int64_t)most < wait)
      wait = (int64_t)most;
    if (poll(fds, used, (int)wait) < 0 && errno != EINTR)
      return 1;
    for (nfds_t i = 3; i < used; ++i)
      if (fds[i].revents)
        for (struct request* r = g_requests; r; r = r->next)
          if (r->suspended && r->fd == fds[i].fd)
          {
            r->gone = true;
            wake(r);
          }
    if (fds[2].revents)
      look_at_networks();
    if (fds[0].revents && !from_kodi())
    {
      say("the player went away");
      return 0;
    }
  }
  say("the network changed");
  return 0;
}

int main(int argc, char** argv)
{
  const char* kodi = KODI_SOCKET;
  const char* page = PAGE_FOLDER;
#ifdef HADES_WEB_TEST_CARD
  if (argc == 3)
  {
    kodi = argv[1];
    page = argv[2];
  }
#else
  (void)argc;
  (void)argv;
#endif
  const char* fds = getenv("LISTEN_FDS");
  int listening = 0;
  socklen_t size = sizeof listening;
  if (!fds || strcmp(fds, "1") != 0 || getsockopt(3, SOL_SOCKET, SO_ACCEPTCONN, &listening, &size) != 0 || !listening)
  {
    say("it is started by hades-web.socket, not by itself");
    return 2;
  }
  fcntl(3, F_SETFD, FD_CLOEXEC);
  fcntl(3, F_SETFL, O_NONBLOCK);
  if (gethostname(g_host, sizeof g_host - 1) != 0)
    g_host[0] = '\0';
  if (!read_page(page) || !watch_networks() || !read_networks())
    return 1;
  if (!g_netCount)
  {
    say("no network card with an address");
    return 1;
  }
  if (!meet_kodi(kodi))
  {
    say("the player is not there: %s", strerror(errno));
    return 1;
  }
  struct MHD_Daemon* daemon = MHD_start_daemon(
      MHD_USE_EPOLL | MHD_ALLOW_SUSPEND_RESUME | MHD_USE_SUPPRESS_DATE_NO_CLOCK, 0, welcome, NULL, handle, NULL, MHD_OPTION_LISTEN_SOCKET, 3,
      MHD_OPTION_CONNECTION_LIMIT, (unsigned)MOST_CONNECTIONS, MHD_OPTION_PER_IP_CONNECTION_LIMIT, (unsigned)MOST_OF_AN_ADDRESS,
      MHD_OPTION_CONNECTION_TIMEOUT, (unsigned)SECONDS_FOR_A_REQUEST, MHD_OPTION_CONNECTION_MEMORY_LIMIT, (size_t)(16 * 1024),
      MHD_OPTION_CLIENT_DISCIPLINE_LVL, 1, MHD_OPTION_NOTIFY_COMPLETED, completed, NULL, MHD_OPTION_NOTIFY_CONNECTION, count, NULL,
      MHD_OPTION_END);
  if (!daemon)
  {
    say("the server did not start");
    return 1;
  }
  if (!confine())
  {
    say("it cannot be confined, and does not answer anybody without that");
    return 1;
  }
  const int result = serve(daemon);
  /* (the kernel closes what is open; MHD_stop_daemon() would close the socket that systemd goes on with) */
  _exit(result);
}
