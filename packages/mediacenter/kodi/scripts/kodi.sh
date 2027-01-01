#!/bin/sh

# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2008-2013 Team XBMC (https://kodi.tv)
# Copyright (C) 2016-present Team LibreELEC (https://libreelec.tv)

. /etc/profile

trap cleanup TERM

KODI_ROOT=$HOME/.kodi

SAVED_ARGS="$@"
CRASHLOG_DIR=$KODI_ROOT/temp

BOOT_STATUS=$HOME/.config/boot.status
NOSAFE_MODE=$HOME/.config/safemode.disable
CRASH_HIST=/run/libreelec/crashes.dat
KODI_MAX_RESTARTS=@KODI_MAX_RESTARTS@
KODI_MAX_SECONDS=@KODI_MAX_SECONDS@

cleanup() {
  # make systemd happy by not exiting immediately but
  # wait for kodi to exit
  while killall -0 kodi.bin &>/dev/null; do
    sleep 0.5
  done
}

command_exists()
{
  command -v $1 &>/dev/null
}

# The stack belongs to the crash report, not to the next Kodi process. Give
# the entire report one allowance, even if more than one core was written.
single_stacktrace()
{
  local dir core rest start now left offset result
  dir=$1
  if [ -f /storage/.config/debug.enhanced ]; then
    set -- -ex "thread apply all bt full" -ex "info registers" \
      -ex "set print asm-demangle on" -ex "disassemble"
  else
    set -- -ex "thread apply all bt"
  fi
  IFS=' ' read -r start rest < /proc/uptime || start=0
  start=${start%%.*}
  for core in "$dir"/core.*kodi.bin.*; do
    [ -f "$core" ] && [ ! -L "$core" ] || continue
    printf '=====>  Core file: %s\n' "$core" >> "$FILE"
    IFS=' ' read -r now rest < /proc/uptime || now=$((start + 18))
    left=$((18 + start - ${now%%.*}))
    if [ "$left" -gt 0 ] && [ "$left" -le 18 ]; then
      offset=$(wc -c < "$FILE")
      # Opening an ALSA mapping in the dump can wait for another player.
      # Keep the debugger away from hardware, even on the way to shutdown.
      result=0
      SYSTEMD_BUS_TIMEOUT=3s /usr/bin/systemd-run --quiet --wait --pipe --collect \
        --service-type=exec --expand-environment=no --setenv=DEBUGINFOD_URLS= \
        -p DefaultDependencies=no -p PrivateDevices=yes -p PrivateNetwork=yes \
        -p ProtectSystem=strict -p NoNewPrivileges=yes -p LimitCORE=0 \
        -p TimeoutStartSec=3s -p "RuntimeMaxSec=${left}s" -p TimeoutStopSec=2s \
        /usr/bin/gdb -nx --batch -iex 'set auto-load off' /usr/lib/kodi/kodi.bin \
        --core="$core" -ex bt "$@" </dev/null >> "$FILE" 2>/dev/null || result=$?
      if [ "$result" -ne 0 ]; then
        printf 'Stack collection stopped (status %s).\n' "$result" >> "$FILE"
      fi
      if ! tail -c "+$((offset + 1))" "$FILE" | grep -q '^#[0-9]'; then
        echo "No stack frames were returned for this core." >> "$FILE"
      fi
    else
      echo "Stack collection reached its time limit." >> "$FILE"
    fi
    # A raw dump can contain private data. Keep only the existing local log.
    rm -f "$core"
  done
}

detect_crash_loop()
{
  # use monotonic time (in case date/time changes after booting)
  NOW_TIME=$(awk '/^now/ {print int($3 / 1000000000)}' /proc/timer_list)
  echo "$NOW_TIME" >> $CRASH_HIST

  NUM_RESTARTS=$(wc -l $CRASH_HIST | cut -d' ' -f1)
  FIRST_RESTART_TIME=$(tail -n $KODI_MAX_RESTARTS $CRASH_HIST | head -n 1)

  # kodi restart loop detected? fail this kodi install
  if [ $NUM_RESTARTS -ge $KODI_MAX_RESTARTS -a $KODI_MAX_SECONDS -ge $((NOW_TIME - FIRST_RESTART_TIME)) ]; then
    return 0
  else
    return 1
  fi
}

activate_safe_mode()
{
  [ -f $NOSAFE_MODE ] && return 0

  BOOT_STATE="$(cat $BOOT_STATUS 2>/dev/null)"

  if [ "${BOOT_STATE:-OK}" = "OK" ]; then
    # generate logfiles zip for the failed kodi
    # Hades: through the filter of the diagnostics, as the share Logfiles gives it (filtered-log-<date>-FAILED.zip in
    # /storage/logfiles); createlog by itself, over SSH, still makes it unfiltered
    /usr/lib/hades-diag/report.sh share FAILED >/dev/null 2>&1

    echo "SAFE" > $BOOT_STATUS
  fi

  return 0
}

print_crash_report()
{
  mkdir -p $CRASHLOG_DIR

  DATE=`date +%Y%m%d%H%M%S`
  FILE="$CRASHLOG_DIR/.kodi_crashlog.log"
  echo "############## kodi CRASH LOG ###############" > $FILE
  echo >> $FILE
  echo "################ SYSTEM INFO ################" >> $FILE
  echo -n " Date: " >> $FILE
  date >> $FILE
  echo " kodi Options: $SAVED_ARGS" >> $FILE
  echo -n " Arch: " >> $FILE
  uname -m >> $FILE
  echo -n " Kernel: " >> $FILE
  uname -rvs >> $FILE
  echo -n " Release: " >> $FILE
  . /etc/os-release
  echo $NAME $VERSION >> $FILE
  echo "############## END SYSTEM INFO ##############" >> $FILE
  echo >> $FILE
  echo "############### STACK TRACE #################" >> $FILE
  if command_exists gdb; then
    single_stacktrace /storage/.cache/cores
  else
    echo "gdb not installed, can't get stack trace." >> $FILE
  fi
  echo "############# END STACK TRACE ###############" >> $FILE
  echo >> $FILE
  echo "################# LOG FILE ##################" >> $FILE
  echo >> $FILE
  cat $KODI_ROOT/temp/kodi.log >> $FILE
  echo >> $FILE
  echo "############### END LOG FILE ################" >> $FILE
  echo >> $FILE
  echo "############ END kodi CRASH LOG #############" >> $FILE
  OFILE="$FILE"
  FILE="$CRASHLOG_DIR/kodi_crashlog_$DATE.log"
  mv "$OFILE" "$FILE"
  ln -sf "$(basename $FILE)" "$CRASHLOG_DIR/kodi_crash.log"
  echo "Crash report available at $FILE"
}

if command_exists gdb; then
  ulimit -c unlimited
fi

# clean up any stale cores. just in case
find /storage/.cache/cores -type f -delete

# clean zero-byte database files that prevent migration/startup
for file in $KODI_ROOT/userdata/Database/*.db; do
  if [ -e "$file" ]; then
    [ -s $file ] || rm -f $file
  fi
done

/usr/lib/kodi/kodi.bin $SAVED_ARGS
RET=$?

# Hades: the last lines of Kodi, which may still be in memory if it crashed or was killed, go to its log
/usr/lib/kodi/kodi-log-finish $KODI_ROOT/temp/kodi.log

if [ $(( ($RET >= 131 && $RET <= 136) || $RET == 139 )) = "1" ] ; then
  # Crashed with core dump
  print_crash_report

  # Cleanup. Keep only youngest 10 reports but current in any case
  rm -f $(ls -1t $CRASHLOG_DIR/kodi_crashlog_*.log | grep -v "$FILE" | tail -n +10)

  # Enable safe mode if a crash loop is detected
  detect_crash_loop && activate_safe_mode
fi

# Filter Kodi powerdown/restartapp/reboot codes to satisfy systemd
[ "$RET" -ge 64 -a "$RET" -le 66 ] && RET=0

exit $RET
