/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026-present Hades
 *
 * One connection to a television: plain, or with TLS where the one that is there is known by its certificate and not by
 * who signed it (a television signs its own). It is the same as the first time, or it is told nothing: no key of the
 * player's is ever sent before that is known. On top of it, what is needed of HTTP and of WebSocket, and no more.
 */
#include "tv.h"

#include <arpa/inet.h>
#include <errno.h>
#include <netinet/in.h>
#include <netinet/tcp.h>
#include <openssl/evp.h>
#include <openssl/rand.h>
#include <openssl/ssl.h>
#include <openssl/x509.h>
#include <poll.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <unistd.h>

#define MS_TO_CONNECT 1500

/* Until there is something, or false. The player is looked at at the same time: nobody else would end this */
static bool wait_for(int fd, short events, long long until)
{
  struct pollfd both[2] = {{.fd = fd, .events = events}, {.fd = STDIN_FILENO, .events = POLLRDHUP}};
  for (;;)
  {
    const long long left = until - clock_ms();
    if (left <= 0)
      return false;
    if (poll(both, 2, left > 1000 ? 1000 : (int)left) < 0 && errno != EINTR)
      return false;
    if (both[1].revents)
      gone();
    if (both[0].revents)
      return true;
  }
}

void wait_ms(long long ms)
{
  wait_for(-1, 0, clock_ms() + ms);
}

void random_bytes(void* out, size_t size)
{
  if (RAND_bytes(out, (int)size) != 1)
    abort();
}

static int connected(uint32_t address, uint16_t port, long long until)
{
  const struct sockaddr_in to = {.sin_family = AF_INET, .sin_port = htons(port), .sin_addr.s_addr = address};
  const int fd = socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0), yes = 1;
  if (fd < 0)
    return -1;
  setsockopt(fd, IPPROTO_TCP, TCP_NODELAY, &yes, sizeof yes);
  int wrong = connect(fd, (const struct sockaddr*)&to, sizeof to) == 0 ? 0 : errno;
  if (wrong == EINPROGRESS)
  {
    const long long own = clock_ms() + MS_TO_CONNECT;
    socklen_t size = sizeof wrong;
    if (!wait_for(fd, POLLOUT, own < until ? own : until))
      wrong = ETIMEDOUT;
    else if (getsockopt(fd, SOL_SOCKET, SO_ERROR, &wrong, &size) != 0)
      wrong = errno;
  }
  if (!wrong)
    return fd;
  close(fd);
  return -1;
}

/* One step of TLS: true: it is done or it can be tried again; false: it is over */
static bool again(struct wire* w, int result, long long until, bool* late)
{
  const int why = SSL_get_error(w->ssl, result);
  if (why != SSL_ERROR_WANT_READ && why != SSL_ERROR_WANT_WRITE)
    return false;
  if (wait_for(w->fd, why == SSL_ERROR_WANT_READ ? POLLIN : POLLOUT, until))
    return true;
  *late = true;
  return false;
}

static const char* shake_hands(struct wire* w, enum secure how, const char* pin, const struct own* own, long long until)
{
  bool late = false;
  int result;
  unsigned char sum[32];
  unsigned int size = 0;
  SSL_CTX* all = SSL_CTX_new(TLS_client_method());
  bool good = all != NULL;
  if (good)
  {
    SSL_CTX_set_options(all, SSL_OP_NO_TICKET | SSL_OP_NO_COMPRESSION | SSL_OP_NO_RENEGOTIATION | SSL_OP_IGNORE_UNEXPECTED_EOF);
    /* (nobody that is known signs these: who it is, is looked at below) */
    SSL_CTX_set_verify(all, SSL_VERIFY_NONE, NULL);
    good = SSL_CTX_set_min_proto_version(all, TLS1_2_VERSION) == 1 &&
           SSL_CTX_set_cipher_list(all, how == SECURE_OLD ? "HIGH:!aNULL:!eNULL:@SECLEVEL=0" : "HIGH:!aNULL:!eNULL:@SECLEVEL=1") == 1;
    if (good && own)
      good = SSL_CTX_use_certificate(all, own->certificate) == 1 && SSL_CTX_use_PrivateKey(all, own->key) == 1;
    good = good && (w->ssl = SSL_new(all)) != NULL && SSL_set_fd(w->ssl, w->fd) == 1;
    SSL_CTX_free(all);
  }
  if (!good)
    return "internal";
  while ((result = SSL_connect(w->ssl)) != 1)
    if (!again(w, result, until, &late))
      return late ? "silent" : "other";
  X509* its = SSL_get1_peer_certificate(w->ssl);
  good = its && X509_digest(its, EVP_sha256(), sum, &size) == 1 && size == sizeof sum;
  X509_free(its);
  if (!good)
    return "other";
  for (size_t i = 0; i < sizeof sum; ++i)
    snprintf(w->pin + 2 * i, 3, "%02x", sum[i]);
  return *pin && strcmp(pin, w->pin) != 0 ? "changed" : NULL;
}

const char* wire_open(struct wire* w, uint32_t address, uint16_t port, enum secure how, const char* pin, const struct own* own, long long until)
{
  wire_close(w);
  w->fd = connected(address, port, until);
  if (w->fd < 0)
    return "unreachable";
  const char* wrong = how == PLAIN ? NULL : shake_hands(w, how, pin, own, until);
  if (wrong)
    wire_close(w);
  return wrong;
}

void wire_close(struct wire* w)
{
  if (w->ssl)
    SSL_free(w->ssl);
  if (w->fd >= 0)
    close(w->fd);
  w->fd = -1;
  w->ssl = NULL;
  w->got = w->at = 0;
  w->pin[0] = 0;
}

bool wire_write(struct wire* w, const void* bytes, size_t length, long long until)
{
  const char* at = bytes;
  bool late = false;
  while (length)
  {
    if (w->fd < 0)
      return false;
    if (w->ssl)
    {
      const int wrote = SSL_write(w->ssl, at, (int)length);
      if (wrote > 0)
        return true; /* (all of it or nothing: it has no other way of its own) */
      if (!again(w, wrote, until, &late))
        return false;
      continue;
    }
    const ssize_t wrote = send(w->fd, at, length, MSG_NOSIGNAL);
    if (wrote > 0)
    {
      at += wrote;
      length -= (size_t)wrote;
    }
    else if ((errno != EAGAIN && errno != EINTR) || !wait_for(w->fd, POLLOUT, until))
      return false;
  }
  return true;
}

bool wire_more(struct wire* w, long long until, bool* late)
{
  *late = false;
  if (w->at)
  {
    memmove(w->bytes, w->bytes + w->at, w->got - w->at);
    w->got -= w->at;
    w->at = 0;
  }
  /* (no answer that is understood here is as long) */
  if (w->fd < 0 || w->got == MOST_ANSWER)
    return false;
  for (;;)
  {
    if (clock_ms() >= until)
    {
      *late = true;
      return false;
    }
    if (w->ssl)
    {
      const int read = SSL_read(w->ssl, w->bytes + w->got, (int)(MOST_ANSWER - w->got));
      if (read > 0)
      {
        w->got += (size_t)read;
        return true;
      }
      if (!again(w, read, until, late))
        return false;
      continue;
    }
    const ssize_t read = recv(w->fd, w->bytes + w->got, MOST_ANSWER - w->got, 0);
    if (read > 0)
    {
      w->got += (size_t)read;
      return true;
    }
    if (read == 0 || (errno != EAGAIN && errno != EINTR))
      return false;
    if (!wait_for(w->fd, POLLIN, until))
    {
      *late = true;
      return false;
    }
  }
}

/* --------------------------------------------------------------------------------------------------------------- HTTP */

/* What a line of the head says, as in "\ncontent-length:"; NULL: it has none */
static const char* head_of(const char* head, const char* name)
{
  for (const char* at = head; (at = strchr(at, '\n')) != NULL; ++at)
    if (strncasecmp(at + 1, name, strlen(name)) == 0)
    {
      at += 1 + strlen(name);
      return at + strspn(at, " ");
    }
  return NULL;
}

/* The parts of a body that comes in parts, together. 1: all of it; 0: there is more to come; -1: it is not written so */
static int together(char* body, size_t length, size_t* whole)
{
  size_t at = 0, to = 0;
  for (;;)
  {
    size_t size = 0, digits = 0;
    for (; at < length && digits < 7; ++at, ++digits)
    {
      const char c = body[at];
      const int digit = c >= '0' && c <= '9' ? c - '0' : (c | 0x20) >= 'a' && (c | 0x20) <= 'f' ? (c | 0x20) - 'a' + 10 : -1;
      if (digit < 0)
        break;
      size = size * 16 + (size_t)digit;
    }
    const char* line = memchr(body + at, '\n', length - at);
    if (!line)
      return length - at > 256 ? -1 : 0;
    if (!digits || digits == 7)
      return -1;
    at = (size_t)(line - body) + 1;
    if (!size)
    {
      *whole = to;
      return 1;
    }
    if (length - at < size + 2)
      return 0;
    memmove(body + to, body + at, size);
    to += size;
    at += size;
    if (body[at] != '\r' || body[at + 1] != '\n')
      return -1;
    at += 2;
  }
}

int http_ask(struct wire* w, const char* line, const char* head, const char* body, long long until, struct json* answer)
{
  char ask[4096];
  const struct in_addr to = {.s_addr = 0};
  struct sockaddr_in there = {.sin_addr = to};
  socklen_t size = sizeof there;
  char host[INET_ADDRSTRLEN] = "";
  *answer = (struct json){0};
  if (w->fd < 0 || getpeername(w->fd, (struct sockaddr*)&there, &size) != 0 || !inet_ntop(AF_INET, &there.sin_addr, host, sizeof host))
    return 0;
  const int n = snprintf(ask, sizeof ask, "%s HTTP/1.1\r\nHost: %s:%u\r\nConnection: close\r\nAccept: application/json, */*\r\n%s", line, host, ntohs(there.sin_port), head);
  if (n < 0 || (size_t)n >= sizeof ask)
    return 0;
  int m = body ? snprintf(ask + n, sizeof ask - (size_t)n, "Content-Type: application/json\r\nContent-Length: %zu\r\n\r\n%s", strlen(body), body)
               : snprintf(ask + n, sizeof ask - (size_t)n, strncmp(line, "POST", 4) == 0 ? "Content-Length: 0\r\n\r\n" : "\r\n");
  if (m < 0 || (size_t)(n + m) >= sizeof ask || !wire_write(w, ask, (size_t)(n + m), until))
    return 0;
  for (bool over = false, late; !over;)
  {
    over = !wire_more(w, until, &late);
    if (over && late)
      return 0;
    w->bytes[w->got] = 0;
    char* end = strstr(w->bytes, "\r\n\r\n");
    if (!end)
    {
      if (over || w->got > 16384)
        return 0;
      continue;
    }
    if (w->got < 12 || strncmp(w->bytes, "HTTP/1.", 7) != 0 || w->bytes[8] != ' ')
      return 0;
    const int number = atoi(w->bytes + 9);
    if (number < 100 || number > 599)
      return 0;
    end[2] = 0; /* (the head is a text of its own) */
    char* const from = end + 4;
    const size_t have = w->got - (size_t)(from - w->bytes);
    const char* length = head_of(w->bytes, "content-length:");
    const char* parts = head_of(w->bytes, "transfer-encoding:");
    size_t whole = have;
    int done = over;
    if (parts && strncasecmp(parts, "chunked", 7) == 0)
    {
      /* (they are put together in their place, so once and for all) */
      static char copy[MOST_ANSWER];
      memcpy(copy, from, have);
      done = together(copy, have, &whole);
      if (done > 0)
        memcpy(from, copy, whole);
      if (done < 0)
        return 0;
    }
    else if (length)
    {
      const long says = strtol(length, NULL, 10);
      if (says < 0 || says > MOST_ANSWER)
        return 0;
      done = have >= (size_t)says;
      whole = (size_t)says;
    }
    if (done)
    {
      from[whole] = 0;
      *answer = (struct json){from, whole};
      return number;
    }
    end[2] = '\r';
  }
  return 0;
}

/* ---------------------------------------------------------------------------------------------------------- WebSocket */

bool ws_open(struct wire* w, long long until)
{
  unsigned char raw[16], sum[20];
  char key[32], ask[512], told[128], want[32];
  unsigned int size = 0;
  bool late;
  random_bytes(raw, sizeof raw);
  EVP_EncodeBlock((unsigned char*)key, raw, sizeof raw);
  const int n = snprintf(ask, sizeof ask,
                         "GET / HTTP/1.1\r\nHost: television\r\nUpgrade: websocket\r\nConnection: Upgrade\r\nSec-WebSocket-Key: %s\r\n"
                         "Sec-WebSocket-Version: 13\r\n\r\n", key);
  if (!wire_write(w, ask, (size_t)n, until))
    return false;
  const char* end;
  do
  {
    if (w->got > 8192 || !wire_more(w, until, &late))
      return false;
    w->bytes[w->got] = 0;
  } while (!(end = strstr(w->bytes, "\r\n\r\n")));
  snprintf(told, sizeof told, "%s258EAFA5-E914-47DA-95CA-C5AB0DC85B11", key);
  if (EVP_Digest(told, strlen(told), sum, &size, EVP_sha1(), NULL) != 1 || size != sizeof sum)
    return false;
  EVP_EncodeBlock((unsigned char*)want, sum, sizeof sum);
  w->bytes[(size_t)(end - w->bytes) + 2] = 0;
  const char* has = head_of(w->bytes, "sec-websocket-accept:");
  const bool good = strncmp(w->bytes, "HTTP/1.1 101", 12) == 0 && has && strncmp(has, want, strlen(want)) == 0;
  w->at = (size_t)(end - w->bytes) + 4;
  return good;
}

/* (each frame of the one that asks has its bytes changed with four that are said in it: RFC 6455, 5.3) */
static bool frame(struct wire* w, unsigned char what, const char* bytes, size_t length, long long until)
{
  static unsigned char out[8192];
  size_t n = 0;
  if (length + 8 > sizeof out)
    return false;
  out[n++] = 0x80 | what;
  if (length < 126)
    out[n++] = (unsigned char)(0x80 | length);
  else
  {
    out[n++] = 0x80 | 126;
    out[n++] = (unsigned char)(length >> 8);
    out[n++] = (unsigned char)length;
  }
  unsigned char* const mask = out + n;
  random_bytes(mask, 4);
  n += 4;
  for (size_t i = 0; i < length; ++i)
    out[n + i] = (unsigned char)bytes[i] ^ mask[i % 4];
  return wire_write(w, out, n + length, until);
}

bool ws_say(struct wire* w, const char* text, size_t length, long long until)
{
  return frame(w, 1, text, length, until);
}

bool ws_next(struct wire* w, struct json* text, long long until, bool* late)
{
  size_t joined = 0; /* of a text that comes in more than one frame, which are put together at w->at */
  bool open = false;
  *late = false;
  for (;;)
  {
    const unsigned char* f = (const unsigned char*)w->bytes + w->at + joined;
    const size_t left = w->got - w->at - joined;
    const size_t head = left < 2 ? 2 : f[1] == 127 ? 10 : f[1] == 126 ? 4 : 2;
    if (left < head)
    {
      if (!wire_more(w, until, late))
        return false;
      continue;
    }
    size_t length = f[1];
    if (length == 126)
      length = (size_t)f[2] << 8 | f[3];
    else if (length == 127)
    {
      length = 0;
      for (int i = 2; i < 10; ++i)
        length = length > MOST_ANSWER ? length : length << 8 | f[i];
    }
    const unsigned char what = f[0] & 15;
    /* (bits that nobody agreed on; one that changes its bytes, which the one that answers must not; or too long) */
    if (f[0] & 0x70 || f[1] & 0x80 || length > MOST_ANSWER - 16 - joined || (what >= 8 && (length > 125 || !(f[0] & 0x80))))
      return false;
    if (left < head + length)
    {
      if (!wire_more(w, until, late))
        return false;
      continue;
    }
    char* const start = w->bytes + w->at + joined;
    if (what >= 8)
    {
      char echo[125];
      memcpy(echo, start + head, length);
      memmove(start, start + head + length, left - head - length);
      w->got -= head + length;
      if (what == 8 || (what != 9 && what != 10) || (what == 9 && !frame(w, 10, echo, length, until)))
        return false;
      continue;
    }
    /* (a text, and what goes on with one) */
    if (what != (open ? 0 : 1))
      return false;
    open = true;
    const bool last = f[0] & 0x80;
    memmove(start, start + head, left - head);
    w->got -= head;
    joined += length;
    if (last)
    {
      *text = (struct json){w->bytes + w->at, joined};
      w->at += joined;
      return true;
    }
  }
}
