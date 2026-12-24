# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Shared by wake_test.sh and flash_test.sh. Each change gets a private machine.
# Keep the results in declaration order even when the workers finish out of order.

boot_setup() {
  local applets app limit key list n=0
  BOOT_JOBS=${REGRESS_BOOT_JOBS-1}
  limit=${REGRESS_JOBS-8}
  [[ $BOOT_JOBS =~ ^[1-8]$ && $limit =~ ^[1-9][0-9]*$ ]] || return 2
  if [[ $limit == ? ]] && (( BOOT_JOBS > limit )); then BOOT_JOBS=$limit; fi
  BOOT_EXPECTED=()
  while read -r key list; do
    n=$((n+1))
    [[ $key == M$n && -n $list ]] || return 2
    BOOT_EXPECTED[n]=$list
  done < "$3" || return 2
  (( n == $1 )) || return 2
  mkdir "$T/bb" || return 2
  applets=$("$BBI" --list) && [[ -n $applets ]] || return 2
  while IFS= read -r app; do
    [[ -n $app && $app != */* ]] && ln -s "$BBI" "$T/bb/$app" || return 2
  done <<< "$applets"
  [[ -x $T/bb/sh ]] || return 2
  BOOT_LOGS=${REGRESS_BOOT_LOGS:-$T/logs}
  mkdir -m 700 -- "$BOOT_LOGS" || return 2
  BOOT_COUNT=$1
  BOOT_CHECKS=$2
  BOOT_KEYS=()
  BOOT_ORDER=()
  BOOT_PIDS=()
  BOOT_NAMES=()
  BOOT_RC=()
  MUT_MISSED=0
}

boot_record() {
  # Ignore only the trailing values printed for diagnostics.
  BOOT_KEYS+=("${1%% (*}")
}

boot_baseline() {
  if (( TREE_FAILS || ${NOTRUN:-0} || ${#BOOT_KEYS[@]} != BOOT_CHECKS )); then
    echo "Incomplete or failed baseline, cannot judge mutations" >&2
    return 1
  fi
  printf '%s\n' "${BOOT_KEYS[@]}" > "$T/checks"
}

boot_worker() {
  trap - EXIT
  local parent=$T
  local T="$parent/M$1" FAILS=0 NOTRUN=0
  local -a BOOT_KEYS=()
  mkdir "$T" && ln -s "$parent/bb" "$T/bb" || return 2
  boot_cases "$@" || return 2
  (( NOTRUN == 0 && ${#BOOT_KEYS[@]} == BOOT_CHECKS )) || return 2
  printf '%s\n' "${BOOT_KEYS[@]}" > "$T/checks" && cmp "$parent/checks" "$T/checks" || return 2
  echo "$FAILS" > "$T/count"
}

boot_change() {
  local status=0
  sed -e "$2" "$1" > "$T/changed" || return 2
  cmp -s "$1" "$T/changed" || status=$?
  (( status == 1 )) || { echo "Missing change or unreadable source"; return 2; }
  "$T/bb/sh" -n "$T/changed"
}

boot_reap() {
  local id pid rc=0
  # Collect the first available result, but print it in declaration order.
  # Older Bash versions can still wait for one specific worker at a time.
  if (( ${#BOOT_PIDS[@]} > 1 &&
        (BASH_VERSINFO[0] > 5 || (BASH_VERSINFO[0] == 5 && BASH_VERSINFO[1] >= 1)) )); then
    wait -n -p pid "${BOOT_PIDS[@]}" || rc=$?
  fi
  for id in "${!BOOT_PIDS[@]}"; do
    if [[ -z ${pid:-} ]]; then
      rc=0
      wait "${BOOT_PIDS[id]}" || rc=$?
    elif [[ ${BOOT_PIDS[id]} != "$pid" ]]; then
      continue
    fi
    BOOT_RC[id]=$rc
    unset 'BOOT_PIDS[id]'
    return 0
  done
  echo "Unexpected worker" >&2
  exit 2
}

mutation() {
  local id=$1
  if [[ ! $id =~ ^[1-9][0-9]?$ ]] || (( id > BOOT_COUNT )) || [[ -n ${BOOT_NAMES[id]+x} || -z $2 ]]; then
    echo "Invalid or repeated mutation M$id" >&2
    MUT_MISSED=$((MUT_MISSED+1))
    return 1
  fi
  if (( ${#BOOT_PIDS[@]} >= BOOT_JOBS )); then boot_reap; fi
  BOOT_NAMES[id]=$2
  BOOT_ORDER+=("$id")
  boot_worker "$@" > "$BOOT_LOGS/M$id.log" 2>&1 &
  BOOT_PIDS[id]=$!
}

boot_finish() {
  local id label log count first
  while (( ${#BOOT_PIDS[@]} )); do boot_reap; done
  if (( ${#BOOT_ORDER[@]} != BOOT_COUNT )); then
    echo "Expected $BOOT_COUNT mutations, found ${#BOOT_ORDER[@]}" >&2
    MUT_MISSED=$((MUT_MISSED+1))
  fi
  for id in "${BOOT_ORDER[@]}"; do
    label="mutation M$id (${BOOT_NAMES[id]})"
    log=$BOOT_LOGS/M$id.log
    if (( BOOT_RC[id] == 0 )) && read -r count < "$T/M$id/count" &&
       [[ $count =~ ^[1-9][0-9]*$ ]] && boot_verify "$log" "$id" "$count"; then
      first=
      if [[ $1 == flash ]]; then
        first=$(grep -a -m1 '^  FAIL ' "$log") || return 2
        first=", first: ${first:7}"
      fi
      echo "$label caught: $count check(s) failed$first"
    else
      echo "$label NOT caught or unexpected result (worker ${BOOT_RC[id]})"
      cat "$log" >&2
      MUT_MISSED=$((MUT_MISSED+1))
    fi
  done
  return 0
}

# Require the precise failing checks in order. A failure elsewhere cannot
# stand in for one that disappeared. Flash has two pairs named 17a and
# 17b, so distinguish the two-disk cases from the ACPI checks.
boot_verify() {
  awk -v expected="${BOOT_EXPECTED[$2]}" -v failures="$3" -v checks="$BOOT_CHECKS" '
    NR == FNR { labels[NR] = $0; next }
    /^  (ok   |FAIL )/ {
      label = substr($0, 8)
      sub(/ \(.*/, "", label)
      if (++n > checks || label != labels[n]) bad = 1
      if ($1 == "FAIL") {
        id = $2
        if (id ~ /^17[ab]$/ && $3 == "two,") id = id "-disk"
        found = found (count++ ? " " : "") id
      }
      next
    }
    /^  (ok|FAIL)|^  not run:|^grep: |^awk: |^sed: |syntax error|integer expected/ { bad = 1 }
    END { exit (bad || n != checks || count != failures || found != expected) }
  ' "$T/checks" "$1"
}
