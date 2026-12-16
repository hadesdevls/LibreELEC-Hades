// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// fakecec.c: a kernel CEC adapter at /dev/cec0 for libCEC's Linux backend on the host (LD_PRELOAD), so that its
// logical addresses can be tested without a CEC line. The rules are those of the kernel (Linux 7.4,
// drivers/media/cec/core/cec-adap.c and cec-api.c):
// - CEC_ADAP_S_LOG_ADDRS ignores log_addr[] and claims the first free address of the type (cec_config_log_addr():
//   up to three polls, an acknowledged poll means taken, a refused one free, and three that are neither leave the
//   address taken); a claim again after a hot plug starts from the address held before;
// - CEC_TRANSMIT refuses (EINVAL) a message of more than one byte from an address the adapter does not hold, or to
//   one it holds, and a poll of 0xf; a poll of an address it holds is refused on the spot (NACK);
// - each change of the addresses or of the physical address is a CEC_EVENT_STATE_CHANGE to every open file.
// The bus (environment):
//   FAKECEC_LOG      the log of this adapter (required): one line per claim, transmit, hot plug and key
//   FAKECEC_TAKEN    addresses that another device holds, as hex digits ("1" or "13"); the TV (0) always answers
//   FAKECEC_UNCLEAR  addresses whose polls are neither acknowledged nor refused (a line that times out)
//   FAKECEC_HPD_AT   ms after the first claim of a device type: the display goes away and comes back (the
//                    adapter is unconfigured and claims again from the address it held)
//   FAKECEC_HPD_TAKEN  an address that another device takes while the display is away
//   FAKECEC_KEYS_AT  ms after the first claim, separated by commas: the TV sends <User Control Pressed> "up" to
//                    the address the adapter holds then, and <User Control Released> to it 70 ms later, the
//                    soonest a CEC line carries it (the signal free time of a new frame of the same initiator,
//                    7 bit periods of 2.4 ms, then a start bit of 4.5 ms and two blocks of 24 ms, 69.3 ms; libCEC
//                    gives a release the time since its press, and one in the same millisecond, none, as a press)
// The TV answers <Give Device Power Status> (on), <Give Physical Address>, <Give OSD Name>, <Get CEC Version> and
// <Get Menu Language>, and refuses <Give Device Vendor ID> (<Feature Abort>).
#define _GNU_SOURCE
#include <dlfcn.h>
#include <errno.h>
#include <fcntl.h>
#include <linux/cec.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/select.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#ifndef CEC_LOG_ADDRS_FL_CONFIG_FAILED
#define CEC_LOG_ADDRS_FL_CONFIG_FAILED (1 << 3) /* Linux 7.4 uapi; older host headers lack it */
#endif
#define FAKE_PATH "/dev/cec0"
#define MAXFD 1024
#define EVQ 32
#define RXQ 64
#define PA_VALID 0x1000
#define KEY_RELEASE_MS 70

static pthread_mutex_t mu = PTHREAD_MUTEX_INITIALIZER;
static bool fake[MAXFD];
static struct cec_event evq[MAXFD][EVQ];
static int evn[MAXFD];
static struct cec_msg rxq[RXQ];
static int rxn;
static int follower = -1;

static uint16_t pa = PA_VALID;
static struct cec_log_addrs las;
static bool configured;
static bool taken[16], unclear[16];
static long hpd_at = -1, keys_at[8];
static int nkeys, hpd_taken = -1;
static bool hpd_done, keys_done[8], keys_released[8];
static long keys_release_at[8];
static int keys_to[8];
static long first_claim = -1;
static FILE *lg;
static bool ready;

static long now_ms(void)
{
  struct timespec ts;
  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

static long t_start;

static void say(const char *fmt, ...)
{
  va_list ap;
  if (!lg)
    return;
  fprintf(lg, "%6ld ", now_ms() - t_start);
  va_start(ap, fmt);
  vfprintf(lg, fmt, ap);
  va_end(ap);
  fputc('\n', lg);
  fflush(lg);
}

static void hexset(const char *v, bool *set)
{
  for (; v && *v; v++)
  {
    int d = (*v >= '0' && *v <= '9') ? *v - '0' : (*v >= 'a' && *v <= 'f') ? *v - 'a' + 10 : -1;
    if (d >= 0 && d < 15)
      set[d] = true;
  }
}

static void setup(void)
{
  const char *v;
  if (ready)
    return;
  ready = true;
  t_start = now_ms();
  if ((v = getenv("FAKECEC_LOG")))
    lg = fopen(v, "a");
  hexset(getenv("FAKECEC_TAKEN"), taken);
  hexset(getenv("FAKECEC_UNCLEAR"), unclear);
  taken[0] = true;
  if ((v = getenv("FAKECEC_HPD_AT")) && *v)
    hpd_at = atol(v);
  if ((v = getenv("FAKECEC_HPD_TAKEN")) && *v)
    hpd_taken = (int)strtol(v, NULL, 16);
  if ((v = getenv("FAKECEC_KEYS_AT")))
  {
    char buf[256], *s, *save = NULL;
    snprintf(buf, sizeof(buf), "%s", v);
    for (s = strtok_r(buf, ",", &save); s && nkeys < 8; s = strtok_r(NULL, ",", &save))
      keys_at[nkeys++] = atol(s);
  }
  memset(&las, 0, sizeof(las));
  say("START taken=%s unclear=%s hpd_at=%ld", getenv("FAKECEC_TAKEN") ? getenv("FAKECEC_TAKEN") : "",
      getenv("FAKECEC_UNCLEAR") ? getenv("FAKECEC_UNCLEAR") : "", hpd_at);
}

static void post_state(int only)
{
  for (int fd = 0; fd < MAXFD; fd++)
  {
    if (!fake[fd] || (only >= 0 && fd != only) || evn[fd] >= EVQ)
      continue;
    struct cec_event *e = &evq[fd][evn[fd]++];
    memset(e, 0, sizeof(*e));
    e->event = CEC_EVENT_STATE_CHANGE;
    e->ts = (uint64_t)now_ms() * 1000000ULL;
    e->state_change.phys_addr = pa;
    e->state_change.log_addr_mask = las.log_addr_mask;
  }
}

static void rx(uint8_t initiator, uint8_t destination, const uint8_t *op, int n)
{
  if (follower < 0 || rxn >= RXQ)
    return;
  struct cec_msg *m = &rxq[rxn++];
  memset(m, 0, sizeof(*m));
  m->len = 1 + n;
  m->msg[0] = (uint8_t)(initiator << 4 | destination);
  memcpy(m->msg + 1, op, n);
  m->rx_status = CEC_RX_STATUS_OK;
  m->rx_ts = (uint64_t)now_ms() * 1000000ULL;
}

// the result of a poll of an address on the bus
static uint8_t bus_poll(int la)
{
  if (taken[la])
    return CEC_TX_STATUS_OK;
  if (unclear[la])
    return CEC_TX_STATUS_TIMEOUT | CEC_TX_STATUS_MAX_RETRIES;
  return CEC_TX_STATUS_NACK | CEC_TX_STATUS_MAX_RETRIES;
}

static const uint8_t *type_list(int type, int *n)
{
  static const uint8_t tv[] = {0, 14}, rec[] = {1, 2, 9}, tun[] = {3, 6, 7, 10}, play[] = {4, 8, 11}, aud[] = {5},
                       spec[] = {14};
  switch (type)
  {
  case CEC_LOG_ADDR_TYPE_TV: *n = 2; return tv;
  case CEC_LOG_ADDR_TYPE_RECORD: *n = 3; return rec;
  case CEC_LOG_ADDR_TYPE_TUNER: *n = 4; return tun;
  case CEC_LOG_ADDR_TYPE_PLAYBACK: *n = 3; return play;
  case CEC_LOG_ADDR_TYPE_AUDIOSYSTEM: *n = 1; return aud;
  default: *n = 1; return spec;
  }
}

// cec_config_log_addr(): 1 claimed, 0 taken
static int try_la(int la)
{
  for (int i = 0; i < 3; i++)
  {
    uint8_t s = bus_poll(la);
    if (s & CEC_TX_STATUS_OK)
    {
      say("CLAIM-POLL %X taken", la);
      return 0;
    }
    if (s & CEC_TX_STATUS_NACK)
    {
      say("CLAIM-POLL %X free", la);
      return 1;
    }
  }
  say("CLAIM-POLL %X neither acknowledged nor refused three times: taken", la);
  return 0;
}

// cec_config_thread_func() for one address; las.log_addr[0] holds the address held before (or invalid)
static void claim(void)
{
  int n, la = -1;
  const uint8_t *list;
  uint8_t last = las.log_addr[0];
  las.log_addr_mask = 0;
  las.flags &= ~CEC_LOG_ADDRS_FL_CONFIG_FAILED;
  if (las.log_addr_type[0] == CEC_LOG_ADDR_TYPE_UNREGISTERED)
    la = CEC_LOG_ADDR_UNREGISTERED;
  else
  {
    if (first_claim < 0)
      first_claim = now_ms();
    list = type_list(las.log_addr_type[0], &n);
    bool inlist = false;
    for (int j = 0; j < n; j++)
      inlist |= list[j] == last;
    if (last == CEC_LOG_ADDR_INVALID || !inlist)
      last = list[0];
    if (try_la(last))
      la = last;
    else
      for (int j = 0; j < n && la < 0; j++)
        if (list[j] != last && try_la(list[j]))
          la = list[j];
    if (la < 0 && (las.flags & CEC_LOG_ADDRS_FL_ALLOW_UNREG_FALLBACK))
      la = CEC_LOG_ADDR_UNREGISTERED;
  }
  if (la < 0)
  {
    las.log_addr[0] = CEC_LOG_ADDR_INVALID;
    las.flags |= CEC_LOG_ADDRS_FL_CONFIG_FAILED;
    configured = false;
    say("CLAIMED type %u: none (config failed)", las.log_addr_type[0]);
  }
  else
  {
    las.log_addr[0] = (uint8_t)la;
    las.log_addr_mask = (uint16_t)(1 << la);
    configured = true;
    say("CLAIMED type %u: %X mask %04x", las.log_addr_type[0], la, las.log_addr_mask);
  }
  post_state(-1);
}

static void tick(void)
{
  long t;
  if (first_claim < 0)
    return;
  t = now_ms() - first_claim;
  if (hpd_at >= 0 && !hpd_done && t >= hpd_at)
  {
    hpd_done = true;
    say("HPD low: unconfigured, physical address invalid");
    pa = CEC_PHYS_ADDR_INVALID;
    las.log_addr_mask = 0;
    configured = false;
    post_state(-1);
    if (hpd_taken >= 0 && hpd_taken < 15)
    {
      taken[hpd_taken] = true;
      say("BUS another device takes %X", hpd_taken);
    }
    pa = PA_VALID;
    say("HPD high: physical address %04x, claim again", pa);
    if (las.num_log_addrs)
      claim();
    else
      post_state(-1);
  }
  for (int k = 0; k < nkeys; k++)
  {
    if (keys_done[k] && !keys_released[k] && t >= keys_release_at[k])
    {
      uint8_t release[] = {CEC_MSG_USER_CONTROL_RELEASED};
      keys_released[k] = true;
      rx(0, (uint8_t)keys_to[k], release, 1);
      say("KEY released -> %X", keys_to[k]);
    }
    if (keys_done[k] || t < keys_at[k])
      continue;
    keys_done[k] = true;
    if (!configured || las.log_addr[0] >= 15)
    {
      keys_released[k] = true;
      say("KEY none: no address held");
      continue;
    }
    uint8_t press[] = {CEC_MSG_USER_CONTROL_PRESSED, 0x01};
    rx(0, las.log_addr[0], press, 2);
    keys_to[k] = las.log_addr[0];
    keys_release_at[k] = t + KEY_RELEASE_MS;
    say("KEY up -> %X", las.log_addr[0]);
  }
}

static bool holds(int la) { return la < 16 && (las.log_addr_mask & (1 << la)); }

static int transmit(struct cec_msg *m)
{
  int ini = m->msg[0] >> 4, dst = m->msg[0] & 0xf, op = m->len > 1 ? m->msg[1] : -1;
  m->tx_status = 0;
  if (las.num_log_addrs == 0)
  {
    say("TX %X->%X op %02x: EPERM", ini, dst, op & 0xff);
    return -EPERM;
  }
  if (m->len == 0 || m->len > CEC_MAX_MSG_SIZE)
    return -EINVAL;
  if (m->len == 1)
  {
    if (dst == 0xf)
    {
      say("TX %X->%X poll: EINVAL invalid poll", ini, dst);
      return -EINVAL;
    }
    if (holds(dst))
    {
      m->tx_status = CEC_TX_STATUS_NACK | CEC_TX_STATUS_MAX_RETRIES;
      say("TX %X->%X poll: NACK (an address the adapter holds)", ini, dst);
      return 0;
    }
  }
  if (m->len > 1 && dst != 0xf && holds(dst))
  {
    say("TX %X->%X op %02x: EINVAL destination is the adapter itself", ini, dst, op);
    return -EINVAL;
  }
  if (m->len > 1 && configured && !holds(ini))
  {
    say("TX %X->%X op %02x: EINVAL initiator has unknown logical address %X", ini, dst, op, ini);
    return -EINVAL;
  }
  if (!configured)
  {
    say("TX %X->%X op %02x: ENONET", ini, dst, op & 0xff);
    return -ENONET;
  }
  if (m->len == 1)
    m->tx_status = bus_poll(dst);
  else if (dst == 0xf || taken[dst])
    m->tx_status = CEC_TX_STATUS_OK;
  else
    m->tx_status = CEC_TX_STATUS_NACK | CEC_TX_STATUS_MAX_RETRIES;
  say("TX %X->%X %s%02x: %s", ini, dst, m->len == 1 ? "poll " : "op ", m->len == 1 ? 0 : op,
      (m->tx_status & CEC_TX_STATUS_OK) ? "OK" : (m->tx_status & CEC_TX_STATUS_NACK) ? "NACK" : "UNCLEAR");
  // the TV's answers
  if (dst == 0 && m->len > 1 && (m->tx_status & CEC_TX_STATUS_OK))
  {
    switch (op)
    {
    case CEC_MSG_GIVE_DEVICE_POWER_STATUS: { uint8_t a[] = {CEC_MSG_REPORT_POWER_STATUS, CEC_OP_POWER_STATUS_ON}; rx(0, ini, a, 2); break; }
    case CEC_MSG_GIVE_PHYSICAL_ADDR: { uint8_t a[] = {CEC_MSG_REPORT_PHYSICAL_ADDR, 0, 0, CEC_OP_PRIM_DEVTYPE_TV}; rx(0, 0xf, a, 4); break; }
    case CEC_MSG_GIVE_OSD_NAME: { uint8_t a[] = {CEC_MSG_SET_OSD_NAME, 'T', 'V'}; rx(0, ini, a, 3); break; }
    case CEC_MSG_GET_CEC_VERSION: { uint8_t a[] = {CEC_MSG_CEC_VERSION, CEC_OP_CEC_VERSION_1_4}; rx(0, ini, a, 2); break; }
    case CEC_MSG_GET_MENU_LANGUAGE: { uint8_t a[] = {CEC_MSG_SET_MENU_LANGUAGE, 'e', 'n', 'g'}; rx(0, 0xf, a, 4); break; }
    case CEC_MSG_GIVE_DEVICE_VENDOR_ID: { uint8_t a[] = {CEC_MSG_FEATURE_ABORT, CEC_MSG_GIVE_DEVICE_VENDOR_ID, CEC_OP_ABORT_UNRECOGNIZED_OP}; rx(0, ini, a, 3); break; }
    default: break;
    }
  }
  return 0;
}

static int (*real_open)(const char *, int, ...);
static int (*real_close)(int);
static int (*real_ioctl)(int, unsigned long, ...);
static int (*real_select)(int, fd_set *, fd_set *, fd_set *, struct timeval *);

static void resolve(void)
{
  if (!real_open)
  {
    real_open = dlsym(RTLD_NEXT, "open");
    real_close = dlsym(RTLD_NEXT, "close");
    real_ioctl = dlsym(RTLD_NEXT, "ioctl");
    real_select = dlsym(RTLD_NEXT, "select");
  }
}

static int fake_open(const char *path, int flags, mode_t mode)
{
  resolve();
  if (strcmp(path, FAKE_PATH))
    return real_open(path, flags, mode);
  int fd = real_open("/dev/null", O_RDWR | (flags & O_CLOEXEC));
  if (fd < 0 || fd >= MAXFD)
    return fd;
  pthread_mutex_lock(&mu);
  setup();
  fake[fd] = true;
  evn[fd] = 0;
  post_state(fd); // the initial state of a new file
  pthread_mutex_unlock(&mu);
  return fd;
}

int open(const char *path, int flags, ...)
{
  va_list ap;
  mode_t mode = 0;
  va_start(ap, flags);
  if (flags & (O_CREAT | O_TMPFILE))
    mode = va_arg(ap, mode_t);
  va_end(ap);
  return fake_open(path, flags, mode);
}

int open64(const char *path, int flags, ...)
{
  va_list ap;
  mode_t mode = 0;
  va_start(ap, flags);
  if (flags & (O_CREAT | O_TMPFILE))
    mode = va_arg(ap, mode_t);
  va_end(ap);
  return fake_open(path, flags, mode);
}

int close(int fd)
{
  resolve();
  if (fd >= 0 && fd < MAXFD && fake[fd])
  {
    pthread_mutex_lock(&mu);
    fake[fd] = false;
    evn[fd] = 0;
    if (follower == fd)
    {
      follower = -1;
      rxn = 0;
    }
    pthread_mutex_unlock(&mu);
  }
  return real_close(fd);
}

int ioctl(int fd, unsigned long req, ...)
{
  va_list ap;
  void *arg;
  int rc = 0;
  va_start(ap, req);
  arg = va_arg(ap, void *);
  va_end(ap);
  resolve();
  if (fd < 0 || fd >= MAXFD || !fake[fd])
    return real_ioctl(fd, req, arg);

  pthread_mutex_lock(&mu);
  tick();
  switch (req)
  {
  case CEC_ADAP_G_CAPS: {
    struct cec_caps *c = arg;
    memset(c, 0, sizeof(*c));
    snprintf(c->driver, sizeof(c->driver), "fakecec");
    snprintf(c->name, sizeof(c->name), "fakecec");
    c->available_log_addrs = 1;
    c->capabilities = CEC_CAP_PHYS_ADDR | CEC_CAP_LOG_ADDRS | CEC_CAP_TRANSMIT | CEC_CAP_PASSTHROUGH | CEC_CAP_RC;
    c->version = 0x00070400;
    break;
  }
  case CEC_ADAP_G_PHYS_ADDR: *(uint16_t *)arg = pa; break;
  case CEC_ADAP_G_LOG_ADDRS: *(struct cec_log_addrs *)arg = las; break;
  case CEC_ADAP_S_LOG_ADDRS: {
    struct cec_log_addrs *u = arg;
    if (u->num_log_addrs == 0)
    {
      if (las.num_log_addrs)
      {
        memset(&las, 0, sizeof(las));
        configured = false;
        say("UNCONFIGURE");
        post_state(-1);
      }
      memset(u, 0, sizeof(*u));
      break;
    }
    if (las.num_log_addrs)
    {
      rc = -EBUSY;
      break;
    }
    las = *u;
    las.num_log_addrs = 1;
    las.log_addr[0] = CEC_LOG_ADDR_INVALID; // __cec_s_log_addrs(): what the caller put there is not used
    claim();
    *u = las;
    break;
  }
  case CEC_S_MODE: {
    uint32_t mode = *(uint32_t *)arg;
    if ((mode & CEC_MODE_FOLLOWER_MSK) == CEC_MODE_EXCL_FOLLOWER_PASSTHRU ||
        (mode & CEC_MODE_FOLLOWER_MSK) == CEC_MODE_FOLLOWER)
      follower = fd;
    break;
  }
  case CEC_TRANSMIT: rc = transmit(arg); break;
  case CEC_RECEIVE: {
    if (fd != follower || rxn == 0)
    {
      rc = -EAGAIN;
      break;
    }
    *(struct cec_msg *)arg = rxq[0];
    memmove(rxq, rxq + 1, sizeof(rxq[0]) * (size_t)(rxn - 1));
    rxn--;
    break;
  }
  case CEC_DQEVENT: {
    if (evn[fd] == 0)
    {
      rc = -EAGAIN;
      break;
    }
    *(struct cec_event *)arg = evq[fd][0];
    memmove(evq[fd], evq[fd] + 1, sizeof(evq[fd][0]) * (size_t)(evn[fd] - 1));
    evn[fd]--;
    break;
  }
  default: rc = -ENOTTY; break;
  }
  pthread_mutex_unlock(&mu);
  if (rc < 0)
  {
    errno = -rc;
    return -1;
  }
  return 0;
}

int select(int nfds, fd_set *r, fd_set *w, fd_set *e, struct timeval *tv)
{
  int fd = -1;
  resolve();
  for (int i = 0; i < nfds && i < MAXFD; i++)
    if (fake[i] && ((r && FD_ISSET(i, r)) || (e && FD_ISSET(i, e))))
      fd = i;
  if (fd < 0)
    return real_select(nfds, r, w, e, tv);
  long until = tv ? now_ms() + tv->tv_sec * 1000L + tv->tv_usec / 1000L : -1;
  for (;;)
  {
    bool rd, ex;
    pthread_mutex_lock(&mu);
    tick();
    rd = r && FD_ISSET(fd, r) && fd == follower && rxn > 0;
    ex = e && FD_ISSET(fd, e) && evn[fd] > 0;
    pthread_mutex_unlock(&mu);
    if (rd || ex || (until >= 0 && now_ms() >= until))
    {
      if (r)
        FD_ZERO(r);
      if (w)
        FD_ZERO(w);
      if (e)
        FD_ZERO(e);
      if (rd)
        FD_SET(fd, r);
      if (ex)
        FD_SET(fd, e);
      return (rd ? 1 : 0) + (ex ? 1 : 0);
    }
    struct timespec ts = {0, 5 * 1000000L};
    nanosleep(&ts, NULL);
  }
}
