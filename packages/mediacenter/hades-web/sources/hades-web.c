/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * hades-web: the porter of the page for a phone. It answers browsers of the local network on the one port that systemd
 * opened (hades-web.socket), and hands what they send to the player (Kodi) through its local socket. It has no key of
 * any phone, and cannot read or make what goes by: who takes this program has a page and closed boxes.
 *
 * What it does is decided before the first browser is let in: the files of the page are read into memory, the one
 * connection is opened, to the player or to who answers in its place while it does not (hades-rescue.service), and the
 * addresses of this system's own network cards are noted. From then on a seccomp filter allows it to answer the
 * connections that come and nothing else: no file, no socket or connection of its own, no program. It asks for nothing
 * that was not there when it began; when an address changes, the player goes away or does not answer any more, or nobody
 * has come for a while, it ends, and systemd starts it again when somebody comes.
 *
 * Who is answered: a browser on a network that a card of this system is on (not one of a virtual machine or a
 * container, not one that a router sends here from elsewhere), that names this system by its address or its name (a web
 * page of the Internet that has its own name point here does not), and that sends a box from this very page. A program
 * of the house may send a line too (home automation), and a page may not: whether its key is good is for the player.
 *
 * Called "hades-web key" it is the porter of a phone that comes with a key (hades-key-web.service): the same, at another
 * port and with another one behind it.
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
#include <signal.h>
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
#define RESCUE_SOCKET "/run/hades-web/rescue.sock" /* who answers while the player does not */
#define KEY_SOCKET "/run/hades-key/rescue.sock" /* ... and who answers a phone that comes with a key, never the player */
#define PAGE_FOLDER "/usr/share/hades-web"
/* A browser opens up to six at once to bring the page, and one or two more for what a page listens to and what a finger
   asks for; the page keeps three. Several share an address: two windows of a phone, the phones behind a router of the
   house. So an address may have those of four browsers, one of which begins, and never more than half of them all. */
#define MOST_CONNECTIONS 48
#define MOST_OF_AN_ADDRESS 24
#define MOST_BODY (40 * 1024) /* a piece of a file that a phone sends, closed (Orders.h) */
#define MOST_LINE 256 /* of home automation */
#define MOST_PACKET (64 * 1024)
#define MOST_WAITING (256 * 1024) /* of a stream whose browser does not take it */
#define SECONDS_FOR_A_REQUEST 15 /* without a letter of it */
/* ... and however little by little it comes, or what is given is taken: one letter now and then would keep a place of
   those above for ever */
#define SECONDS_FOR_THE_WHOLE 30
/* ... with nothing asked, after a file: a page is brought by six, and has no use for them afterwards. And after a stream,
   that ends because its page does */
#define SECONDS_AFTER_A_FILE 4
#define SECONDS_TO_TAKE_IT 60
#define SECONDS_WITH_NOBODY 300
/* A player that stands still, all of it, can still have a line open to it, and does not read it: who answers in its place
   is asked then, for a while. (One whose picture alone stands still leaves its door by itself: Service.h) */
#define SECONDS_TO_BEGIN 5
#ifdef HADES_WEB_TEST_CARD
#define SECONDS_TO_ANSWER 3
#define SECONDS_BESIDE 4
#else
#define SECONDS_TO_ANSWER 25
#define SECONDS_BESIDE 120
#endif
#define BOX_TYPE "application/x-hades-box"

enum { CALL = 1, STREAM = 2, GONE = 3, LINE = 4 };
enum { REPLY = 1, PART = 2, END = 3 };

/* The whole of the page, as the folder of the image had it when this began: nothing else has a name here. A page that
   does not fit is not served at all: page-list.py looks at that when the image is made */
#define MOST_FILES 320
#define MOST_OF_A_FILE (4 * 1024 * 1024)
#define MOST_OF_THE_PAGE (24 * 1024 * 1024)
static struct file
{
  char path[96];
  const char* type;
  bool packed; /* what a browser that takes gzip gets in the place of the file of this path (NAME.gz in the folder) */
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
  int kind; /* CALL, STREAM, LINE */
  uint32_t exchange; /* 0: not handed to the player yet, or it is done with it */
  bool suspended;
  bool gone; /* the browser closed its end */
  bool refuse; /* the body is too long */
  bool answered; /* the player's whole answer is in data */
  bool parts; /* the player answers in parts */
  bool ended;
  unsigned char* body;
  size_t bodySize, bodyRoom;
  unsigned char* data;
  size_t size, room;
};
static struct request* g_requests;
/* A connection, from when it is opened */
struct seat
{
  struct seat* next;
  int fd;
  int64_t until; /* 0: it waits for the player, or listens */
  int64_t idle; /* ... and that of one that brought a file or a stream, until something else is asked on it; 0: it did not */
};
static struct seat* g_seats;
static char g_aFile; /* what the state of a connection says where a file is asked for: that has no request of these */
static uint32_t g_exchange;
static int g_kodi = -1;
static bool g_player; /* it is the player that is at the end of g_kodi */
static bool g_beside; /* ... and not, though the player is at its door */
static int64_t g_asked; /* when the player was asked for the first thing since it said anything; 0: it owes nothing */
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

static int64_t now_ms(void)
{
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return (int64_t)t.tv_sec * 1000 + t.tv_nsec / 1000000;
}

/* ------------------------------------------------------------------------------------------- before anybody comes */

static const char* type_of(const char* name)
{
  static const char* const TYPES[][2] = {
      {".html", "text/html; charset=utf-8"}, {".css", "text/css; charset=utf-8"}, {".js", "text/javascript; charset=utf-8"},
      {".json", "application/json"},         {".svg", "image/svg+xml"},           {".ttf", "font/ttf"},
      {".png", "image/png"},                 {".glsl", "text/plain; charset=utf-8"},
  };
  const char* end = strrchr(name, '.');
  for (size_t i = 0; end && i < sizeof(TYPES) / sizeof(TYPES[0]); ++i)
    if (strcmp(end, TYPES[i][0]) == 0)
      return TYPES[i][1];
  return NULL;
}

static bool read_file(const char* folder, const char* below, const char* name)
{
  if (g_fileCount == MOST_FILES)
  {
    say("%s has too many files", folder);
    return false;
  }
  struct file* f = &g_files[g_fileCount];
  char path[512], plain[96];
  const size_t length = strlen(name);
  f->packed = length > 3 && strcmp(name + length - 3, ".gz") == 0;
  snprintf(plain, sizeof plain, "%.*s", (int)(f->packed ? length - 3 : length), name);
  f->type = type_of(plain);
  if (!f->type || strspn(name, "abcdefghijklmnopqrstuvwxyz0123456789_@.-") != strlen(name) ||
      snprintf(path, sizeof path, "%s%s%s", folder, below, name) >= (int)sizeof path ||
      length >= sizeof plain || snprintf(f->path, sizeof f->path, "%s%s", below, plain) >= (int)sizeof f->path)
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
  if (g_kodi >= 0)
    close(g_kodi);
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

/* How long this connection has from now on for what it is at; 0: as long as it takes */
static void give_time(struct MHD_Connection* connection, int seconds)
{
  const union MHD_ConnectionInfo* about = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_SOCKET_CONTEXT);
  struct seat* seat = about ? about->socket_context : NULL;
  if (seat)
    seat->until = seconds ? now_ms() + seconds * 1000 : 0;
}

/* ... and how long it stays if nothing is asked on it, which is never more than that; 0: no less */
static void give_rest(struct MHD_Connection* connection, int seconds)
{
  const union MHD_ConnectionInfo* about = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_SOCKET_CONTEXT);
  struct seat* seat = about ? about->socket_context : NULL;
  if (seat)
    seat->idle = seconds ? now_ms() + seconds * 1000 : 0;
}

/* What a browser sends, as it comes: false when it is more than this kind may have */
static bool take(struct request* r, const char* data, size_t size)
{
  const size_t most = r->kind == LINE ? MOST_LINE : MOST_BODY;
  if (size > most - r->bodySize)
    return false;
  if (r->bodySize + size > r->bodyRoom)
  {
    size_t room = r->bodyRoom ? r->bodyRoom * 2 : 1024;
    while (room < r->bodySize + size)
      room *= 2;
    unsigned char* more = realloc(r->body, room);
    if (!more)
      return false;
    r->body = more;
    r->bodyRoom = room;
  }
  memcpy(r->body + r->bodySize, data, size);
  r->bodySize += size;
  return true;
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

/* An empty call is not of any phone, and is refused: that is an answer */
static bool answers(void)
{
  struct pollfd line = {g_kodi, POLLIN, 0};
  return to_kodi(CALL, ++g_exchange, NULL, 0) && poll(&line, 1, SECONDS_TO_BEGIN * 1000) == 1;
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
    g_asked = 0;
    if (got < 5)
      continue;
    const uint32_t exchange = (uint32_t)packet[1] | (uint32_t)packet[2] << 8 | (uint32_t)packet[3] << 16 | (uint32_t)packet[4] << 24;
    struct request* r = g_requests;
    while (r && (r->exchange != exchange || !exchange))
      r = r->next;
    if (!r)
    {
      /* its browser went away. One that listened is told of again: when it went, the player may have had no room for that */
      if (packet[0] == PART)
        to_kodi(GONE, exchange, NULL, 0);
      continue;
    }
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
       "default-src 'none'; script-src 'self'; style-src 'self'; font-src 'self'; img-src 'self' blob:; connect-src 'self'; manifest-src 'self'; "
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
    /* (".local", or "-2.local": what avahi calls this system where another one of the network has its name already) */
    const size_t digits = *rest == '-' ? strspn(rest + 1, "0123456789") : 0;
    if (digits && digits <= 3 && strncasecmp(rest + 1 + digits, ".local", 6) == 0)
      rest += 1 + digits;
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

/* A line comes from a program of the house (home automation), never from a page: a browser always says that it is one */
static bool from_a_program(struct MHD_Connection* connection)
{
  static const char* const OF_A_BROWSER[] = {"Origin", "Referer", "Sec-Fetch-Site", "Sec-Fetch-Mode", "Sec-Fetch-Dest"};
  for (size_t i = 0; i < sizeof(OF_A_BROWSER) / sizeof(OF_A_BROWSER[0]); ++i)
    if (MHD_lookup_connection_value(connection, MHD_HEADER_KIND, OF_A_BROWSER[i]))
      return false;
  return true;
}

/* Those of a browser say "gzip, deflate"; one that says anything of its own about gzip gets the file as it is */
static bool takes_packed(struct MHD_Connection* connection)
{
  const char* takes = MHD_lookup_connection_value(connection, MHD_HEADER_KIND, "Accept-Encoding");
  const char* gzip = takes ? strstr(takes, "gzip") : NULL;
  return gzip && (gzip == takes || gzip[-1] == ' ' || gzip[-1] == ',') && (gzip[4] == '\0' || gzip[4] == ',');
}

static const struct file* file_of(struct MHD_Connection* connection, const char* url)
{
  const bool packed = takes_packed(connection);
  const struct file* plain = NULL;
  for (size_t i = 0; i < g_fileCount; ++i)
    if (strcmp(url, g_files[i].path) == 0)
    {
      if (!g_files[i].packed)
        plain = &g_files[i];
      else if (packed)
        return &g_files[i];
    }
  return plain;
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
    MHD_add_response_header(response, "Vary", "Accept-Encoding");
    if (!same)
      MHD_add_response_header(response, "Content-Type", f->type);
    if (!same && f->packed)
      MHD_add_response_header(response, "Content-Encoding", "gzip");
  }
  return answer(connection, same ? MHD_HTTP_NOT_MODIFIED : MHD_HTTP_OK, response);
}

static ssize_t give_parts(void* cls, uint64_t position, char* buffer, size_t most)
{
  struct request* r = cls;
  (void)position;
  /* (said to nobody, but it frees the connection. With an error the library, 1.0.11, closes it and does not count it
     off until the older ones time out: every page that somebody left kept one of the places of its address) */
  if (r->gone || (r->size == 0 && r->ended))
  {
    give_time(r->connection, SECONDS_TO_TAKE_IT);
    return MHD_CONTENT_READER_END_OF_STREAM;
  }
  if (r->size == 0)
  {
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
  if (!r->parts)
    give_time(r->connection, SECONDS_TO_TAKE_IT);
  if (r->answered)
    response = MHD_create_response_from_buffer_copy(r->size, r->data);
  else if (r->parts)
    response = MHD_create_response_from_callback(MHD_SIZE_UNKNOWN, MOST_PACKET, give_parts, r, NULL);
  else
    return refuse(r->connection, MHD_HTTP_BAD_GATEWAY);
  if (response)
  {
    MHD_add_response_header(response, "Content-Type", r->kind == LINE ? "text/plain; charset=utf-8" : BOX_TYPE);
    MHD_add_response_header(response, "Cache-Control", "no-store");
  }
  return answer(r->connection, MHD_HTTP_OK, response);
}

static enum MHD_Result handle(void* cls, struct MHD_Connection* connection, const char* url, const char* method, const char* version,
                              const char* upload, size_t* uploadSize, void** state)
{
  (void)cls;
  (void)version;
  if (*state == &g_aFile)
  {
    const struct file* f = *uploadSize ? NULL : file_of(connection, url);
    give_time(connection, SECONDS_TO_TAKE_IT);
    return f ? give_file(connection, f) : MHD_NO;
  }
  struct request* r = *state;
  if (r)
  {
    if (*uploadSize)
    {
      r->refuse = r->refuse || !take(r, upload, *uploadSize);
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
    const bool handed = to_kodi((uint8_t)r->kind, r->exchange, r->body, r->bodySize);
    /* (a stream may have nothing to say. One that could not be handed counts: the queue is full, so nobody reads it) */
    if (r->kind != STREAM && !g_asked)
      g_asked = now_ms();
    free(r->body); /* (a stream lasts for hours) */
    r->body = NULL;
    r->bodySize = r->bodyRoom = 0;
    if (!handed)
    {
      r->exchange = 0;
      return refuse(connection, MHD_HTTP_SERVICE_UNAVAILABLE);
    }
    give_time(connection, 0);
    r->suspended = true;
    MHD_suspend_connection(connection);
    return MHD_YES;
  }

  give_rest(connection, 0);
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
    if (!file_of(connection, url))
      return refuse(connection, MHD_HTTP_NOT_FOUND);
    /* (given in the next call: the library closes the connection after what is given in the first one, and a browser
       would need one for each file) */
    *state = &g_aFile;
    return MHD_YES;
  }
  if (strcmp(method, "POST") != 0)
    return refuse(connection, MHD_HTTP_METHOD_NOT_ALLOWED);
  const int kind = strcmp(url, "/k") == 0 ? CALL : strcmp(url, "/s") == 0 ? STREAM : strcmp(url, "/a") == 0 ? LINE : 0;
  if (!kind)
    return refuse(connection, MHD_HTTP_NOT_FOUND);
  if (kind == LINE ? !from_a_program(connection) : !from_this_page(connection, host))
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
  (void)why;
  give_time(connection, SECONDS_FOR_THE_WHOLE); /* (for the next one) */
  struct request* r = *state == &g_aFile ? NULL : *state;
  give_rest(connection, *state == &g_aFile || (r && r->kind == STREAM) ? SECONDS_AFTER_A_FILE : 0);
  *state = NULL;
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
  free(r->body);
  free(r->data);
  free(r);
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
  g_connections += code == MHD_CONNECTION_NOTIFY_STARTED ? 1 : -1;
  if (code == MHD_CONNECTION_NOTIFY_STARTED)
  {
    const union MHD_ConnectionInfo* about = MHD_get_connection_info(connection, MHD_CONNECTION_INFO_CONNECTION_FD);
    struct seat* seat = about ? calloc(1, sizeof *seat) : NULL;
    if (!seat)
      return;
    seat->fd = about->connect_fd;
    seat->until = now_ms() + SECONDS_FOR_THE_WHOLE * 1000;
    seat->next = g_seats;
    g_seats = seat;
    *state = seat;
    return;
  }
  for (struct seat** at = &g_seats; *at; at = &(*at)->next)
    if (*at == *state)
    {
      *at = (*at)->next;
      free(*state);
      break;
    }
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

/* The connections whose time is over; how long it is until that of the next one is */
static int64_t cut_slow(void)
{
  const int64_t now = now_ms();
  int64_t next = SECONDS_TO_TAKE_IT * 1000;
  for (struct seat* s = g_seats; s; s = s->next)
  {
    const int64_t end = s->idle && s->idle < s->until ? s->idle : s->until;
    if (end && end <= now)
    {
      shutdown(s->fd, SHUT_RDWR); /* (the library sees it as one that the browser closed) */
      s->until = s->idle = 0;
    }
    else if (end && end - now < next)
      next = end - now;
  }
  return next;
}

static int serve(struct MHD_Daemon* daemon)
{
  const union MHD_DaemonInfo* epoll = MHD_get_daemon_info(daemon, MHD_DAEMON_INFO_EPOLL_FD);
  if (!epoll)
    return 1;
  const int64_t began = now_ms();
  int64_t alone = began;
  while (!g_stop)
  {
    if (MHD_run(daemon) != MHD_YES)
      return 1;
    if (g_connections)
      alone = now_ms();
    const int64_t rest = alone + SECONDS_WITH_NOBODY * 1000 - now_ms();
    if (rest <= 0)
      return 0;
    const int64_t patience = g_asked ? g_asked + SECONDS_TO_ANSWER * 1000 - now_ms() : rest;
    if (g_player && patience <= 0)
    {
      say("the player does not answer");
      return 0;
    }
    /* (the next one asks the player again: best where nobody waits for anything, but whoever asks all the time does not
       keep the others from it) */
    const int64_t beside = now_ms() - began;
    if (g_beside && beside >= SECONDS_BESIDE * 1000 && (!g_asked || beside >= 2 * SECONDS_BESIDE * 1000))
      return 0;
    struct pollfd fds[3 + MOST_CONNECTIONS] = {
        {g_kodi, POLLIN, 0}, {epoll->epoll_fd, POLLIN, 0}, {g_routes, POLLIN, 0}};
    nfds_t used = 3;
    /* (the library does not look at a browser that waits: whether it went away is seen here) */
    for (const struct request* r = g_requests; r && used < 3 + MOST_CONNECTIONS; r = r->next)
      if (r->suspended)
        fds[used++] = (struct pollfd){r->fd, POLLRDHUP, 0};
    MHD_UNSIGNED_LONG_LONG most = 0;
    const int64_t slow = cut_slow();
    int64_t wait = slow < rest ? slow : rest;
    if (g_player && patience < wait)
      wait = patience;
    if (g_beside && wait > 1000)
      wait = 1000;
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

static void ends(int number)
{
  (void)number;
  _exit(0);
}

int main(int argc, char** argv)
{
  /* it is the first process of its own system of processes (PrivatePIDs=), that no signal ends by itself: systemd had to
     wait for it, and to kill it, each time that the page was turned off or the system went down */
  signal(SIGTERM, ends);
  const char* kodi = KODI_SOCKET;
  const char* rescue = RESCUE_SOCKET;
  const char* page = PAGE_FOLDER;
  if (argc == 2 && strcmp(argv[1], "key") == 0) /* hades-key-web.service */
  {
    kodi = NULL;
    rescue = KEY_SOCKET;
  }
#ifdef HADES_WEB_TEST_CARD
  if (argc == 4)
  {
    kodi = *argv[1] == '!' ? NULL : argv[1]; /* (a phone with a key, and where it is not to go) */
    page = argv[2];
    rescue = argv[3];
  }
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
  const bool there = kodi && meet_kodi(kodi);
  const bool elsewhere = !kodi || there || errno == ENOENT || errno == ECONNREFUSED;
  g_player = there && answers();
  g_beside = there && !g_player;
  if (!g_player && (!elsewhere || !meet_kodi(rescue)))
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
