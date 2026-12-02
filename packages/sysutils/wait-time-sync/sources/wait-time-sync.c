/* SPDX-License-Identifier: GPL-2.0-only */
/* Copyright (C) 2020-present Team LibreELEC (https://libreelec.tv) */

#include <sys/timex.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include <string.h>
#include <errno.h>
#include <limits.h>

#define POLL_FREQ 10
/* Hades: without a timeout (the service, which waits for as long as it takes), once a second after this many
 * seconds: a PC that has no network, or whose time never comes, was woken ten times a second for as long as it
 * ran. A wait with a timeout (network-wait, before Kodi starts) looks ten times a second to its end. */
#define SLOW_AFTER 60

/* Hades: flag files created by the NTP clients once they have synchronized the
 * clock. When the RTC runs in local time (/etc/adjtime says LOCAL), or is read as
 * UTC without being written (/run/hades/rtc-never-written), they keep the
 * kernel's STA_UNSYNC set, so that it never writes the RTC, and adjtimex() keeps
 * returning TIME_ERROR. */
static const char *const sync_flags[] = {
  "/run/connman/ntp-synchronized",
  "/run/systemd/timesync/synchronized",
};

static int sync_flag_present(void)
{
  for (size_t i = 0; i < sizeof(sync_flags) / sizeof(sync_flags[0]); i++)
    if (access(sync_flags[i], F_OK) == 0)
      return 1;
  return 0;
}

void usage(char *name)
{
  if (!name)
    name = "wait-time-sync";

  printf("Usage: %s [-t seconds | --timeout seconds]\n", name);
  exit(2);
}

int main(int argc, char** argv)
{
  unsigned timeout = UINT_MAX;
  unsigned looks = 0;
  int forever = 1;
  int rc = 0;

  if (argc == 3)
  {
    unsigned long val;
    char *p;

    if (strcmp(argv[1], "-t") && strcmp(argv[1], "--timeout"))
      usage(argv[0]);
    val = strtoul(argv[2], &p, 0);
    if (*p || val == 0 || val >= UINT_MAX / POLL_FREQ)
      usage(argv[0]);
    timeout = (unsigned)val * POLL_FREQ;
    forever = 0;
  }
  else if (argc != 1)
    usage(argv[0]);

  for ( ; timeout; --timeout)
  {
    struct timex tx = {};

    rc = adjtimex(&tx);
    if (rc != TIME_ERROR)
      break;
    if (sync_flag_present())
    {
      rc = TIME_OK;
      break;
    }
    if (looks < SLOW_AFTER * POLL_FREQ)
      looks++;
    usleep(forever && looks >= SLOW_AFTER * POLL_FREQ ? 1000000U : 1000000U / POLL_FREQ);
  }

  return rc == -1 ? errno : !timeout;
}
