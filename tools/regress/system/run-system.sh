#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-system.sh: the making of an image and system services, on the build host, and the judges of the
# harness itself:
#   harness    regress_verdict.py --selftest, and rg_fails and rg_none on logs made for them: a mutant held to its own
#              checks fails on another check, a signal or a sanitizer report, and "passed: 0" is a run of nothing
#              also a runner told one stage, which must end with an error when a check of it did not pass
#              (named_selftest), and the scheduler of run_partitions.py (test_partitions.py)
#   mkimage    scripts/mkimage (mkimage_test.sh): an image made from stand-ins with the tools of REGRESS_LE_BUILD is whole
#              and what it says, and a run where a step fails ends with an error and leaves nothing made under the
#              image's name; the mkimage of REGRESS_SYSTEM_BEFORE must fail exactly the 9 checks of a step that fails,
#              the one of VERSION.TXT and the one of the file for what is answered in the installer
#   serial     the serial number of the boot partition that scripts/image makes (serial_test.sh): new for every image,
#              also for two of a day at the same minute and second of two hours, and as blkid prints it; the
#              scripts/image of REGRESS_SYSTEM_BEFORE must fail exactly those 2 checks
#   firewall   the firewall of the image (firewall_test.sh): iptables_helper inside the system tree, each mode, a family
#              whose rules are missing or refused, nothing that loads, and iptables.service before connman.service; the
#              helper and the unit of REGRESS_SYSTEM_BEFORE must fail exactly those 6 checks
#   autoshare  the shares that samba-config writes for the drives under /media (../samba/autoshare_test.sh), with the
#              samba-config of REGRESS_SYSTEM_BEFORE as the reference (the smb.conf of ordinary names the same byte for
#              byte); and two mutants of the tree's samba-config that must not pass: one that writes nothing, and one
#              that ends with an error
#   sambaguest what samba-config opens to a guest (../samba/guest_test.sh), as testparm reads it and as the image's smbd
#              lets clients in: with a password, off, and every share without a password as the samba-config of
#              REGRESS_SYSTEM_BEFORE; without a password, the media shares only, also after an update (with a login
#              made) and with a configuration of the user's own; As in LibreELEC kept over an update; no share open
#              where testparm cannot read the file. And the encryption of the shares: none unless it is chosen; who
#              signs in is encrypted where the client can, or refused where it cannot and must; a guest and a client
#              that tries first without a user as they were. The samba-config of REGRESS_SYSTEM_BEFORE must fail
#              exactly the 13 checks of what is new, and each mutant of the tree's exactly its own
#   diagfilter the filter of the diagnostics and pastekodi (diag_filter_test.sh): a password on the kernel's command
#              line in the files that are not logs, the shares of drives that Samba renamed, a DisplayID block cut
#              short or longer than its section, what pastekodi uploads, and the names that nothing in their form
#              tells (a computer, a user, a share, a title); those of REGRESS_SYSTEM_BEFORE must fail exactly those 11
#              checks, and three mutants of the filter exactly theirs
#   diagstate  what the diagnostics say of how LibreELEC Hades is set up (diag_state_test.sh: state.sh): the seal, the
#              menu of systems, the phones by level, the settings that were changed; and no name, key, password or
#              address of anybody. Six mutants must fail exactly their checks
#   savedstarts the folders of the starts that the diagnostics saved, as the report of the settings and the copy to a
#              USB drive read them (saved_starts_test.sh): the filter of this version is set in folder.sh only, a start
#              saved with it is in the report and is something to copy, one of an earlier filter is left out; and four
#              mutants that must fail exactly their checks: report.sh, and to-usb.sh, with a FILTERED of their own, and
#              each taking the folders of every filter
#   autorun    what of the storage starts by itself (autorun_test.py: hades-autorun, its sum and its table): every path of
#              the storage that a file of the image, or a recipe, a script or a patch of Generic, names has a line in the
#              table; every place of the source of Kodi that runs a program, chooses an add-on or names a command is known
#              to it, so that a new one cannot go by unseen; each line tells what is new and what changes, once, and what the system itself writes never; each one
#              is turned off and on again with nothing deleted; and files made to hide something from it, or to make a
#              start wait. Each altered program, sum and table (its MUTANTS) must fail a check of its group
#   nfsdiscovery local UDP replies to an NFS discovery and a unicast request, and both before controls
#   avahi     one mDNS datagram with thousands of distinct entries against the lists of the two schedulers of
#              avahi-core (avahi_sched_test.sh), with the patches of the recipe: little processor time, and the
#              questions and answers that somebody else has just sent still not repeated. Without the patch that
#              bounds them, exactly the 3 checks of the time must fail
#              Then what the other programs of the system bus can do to it (avahi_dbus_test.sh, with the libraries and
#              the dbus-daemon of the image): only the daemon tells a client of the library what was found, and a group
#              takes no more services than its limit. Without the two patches for that, exactly their 5 checks must fail
#   dhcp      the address that connman asks for at a start (dhcp_reboot_test.sh), with the patches of the recipe: from a
#              server that forgot the one of the last time, that kept it, that is slow, that refuses it, and that nobody
#              hears. Without connman-9004, exactly its 2 checks must fail
#              dhcp.wifi: whom iwd connects to by itself, as connman says it (wifi_autoconnect_test.sh); without connman-9005,
#              exactly its 5 checks of a start must fail
#   twointerfaces  a PC with a cable and Wi-Fi in one network, with a NAS in it (two_interfaces_test.sh): what goes to the
#              NAS takes the cable whatever came first, and only the interface of an address says that it has it. Without
#              connman-9006, exactly its 4 checks must fail, and without the sysctl of packages/linux, its other 2
#   mountpoints udevil, with the patches of the recipe and the libraries of the image (mount_points_test.sh): twelve devices
#              with the same label mounted at the same moment, each in a place of its own, and one after another in the
#              same places as before. Removing udevil-9002 fails simultaneous claims. Removing udevil-9003 fails
#              sequential mounts through the media directory symlink used on the image.
#   installerlog a start of the boot entry that installs keeps its journal on the drive it started from (keeplog_test.sh), with
#              the switch of the diagnostics on or off, through their filter, bounded, and nothing in any other start; and
#              seven variants that the test must catch
#   paste     the command that uploads a log (keeplog_test.sh) over a server of the test: a link only where the server
#              gave one, and an error, a page or no answer said to be one; and five variants that the test must catch
#   joystick  the controllers that appear late (joystick_test.sh), in the joystick add-on with the patches of the recipe over a
#              kernel and a udev of the test: a wireless Xbox 360 pad turned on with its receiver already connected, and a
#              pad that goes and comes back between two scans. Without peripheral.joystick-9003, and then without 9002,
#              exactly their checks must fail; and a pad taken for a new one in every scan fails its own
#   systemd   the programs and private libraries of a single build, from Meson through install_pkg to the image,
#              including the units that start Kodi and reset the system. No program from the image runs here.
# What is tested comes from the tree (REGRESS_LE_REF, by git archive); the tools, from REGRESS_LE_BUILD and the system
# tree REGRESS_LE_SYSTEM (default: image/system of REGRESS_LE_BUILD), read only. Every mutant's failure is its own: each
# failed check is one that it takes out (rg_fails with an identity).
# usage: run-system.sh all | verdict [<log>] | <stage>...       (settings: lib/regress.sh)
# Writes only under $REGRESS_WORK/system.
set -uo pipefail
HERE=$(cd "$(dirname "$0")" && pwd)
. "$HERE/../lib/regress.sh"
rg_init system
BEFORE=${REGRESS_SYSTEM_BEFORE:-7ec96f132b}
SYS=${REGRESS_LE_SYSTEM:-${REGRESS_LE_BUILD:-}/image/system}

# before <dest> <path>...: those files of REGRESS_SYSTEM_BEFORE
before() {
  local d=$1
  shift
  rg_fresh "$d"
  git -C "$REGRESS_LE_GIT" archive "$BEFORE" "$@" | tar -x -C "$d"
}

# Exercise the FEL and FFmpeg reader with the same counts but different
# failed checks, missing successful checks, and incomplete runs.
exact_selftest() {
  local log="$1/checks.log" table="$1/checks.expected" c want got body end
  printf 'case\tFAIL: first\ncase\tFAIL: second\n' > "$table" || return 1
  for c in complete other swapped duplicate lost extra short zero timeout signal missing double \
           truncated trailing sanitizer summary badline; do
    want=FAILED
    body='ok: third\nFAIL: first\nFAIL: second'
    end='FAILED\n== exit 1 after 2 s'
    case $c in
      complete) want=PASSED ;;
      other) body='ok: third\nFAIL: other\nFAIL: second' ;;
      swapped) body='ok: third\nFAIL: second\nFAIL: first' ;;
      duplicate) body='ok: third\nFAIL: first\nFAIL: first' ;;
      lost) body='ok: third\nFAIL: first' ;;
      extra) body+='\nFAIL: fourth' ;;
      short) body='FAIL: first\nFAIL: second' ;;
      zero) end='FAILED\n== exit 0 after 2 s' ;;
      timeout) end='FAILED\n== exit 124 after 2 s' ;;
      signal) end='FAILED\n== exit 134 after 2 s' ;;
      missing) end='== exit 1 after 2 s' ;;
      double) body+='\n== exit 0 after 1 s' ;;
      truncated) end=FAILED ;;
      trailing) end+='\nmore' ;;
      sanitizer) body+='\nruntime error: test' ;;
      summary) body+='\nFAILED' ;;
      badline) body+='\nFAIL anything' ;;
    esac
    printf '%b\n%b\n' "$body" "$end" > "$log" || return 1
    got=$(rg_exact_checks "$log" 3 2 FAILED "$table" case)
    if [ "$(rg_say "$got")" != "$want" ]; then echo "$c wanted $want, got $got"; return 1; fi
  done
  printf 'ok: first\nALL PASSED\n== exit 0 after 2 s\n' > "$log" || return 1
  got=$(rg_exact_checks "$log" 1 0 "ALL PASSED")
  [ "$(rg_say "$got")" = PASSED ] || { echo "$got"; return 1; }
  got=$(rg_exact_checks "$log" 2 0 "ALL PASSED")
  [ "$(rg_say "$got")" = FAILED ] || { echo "missed a short reference"; return 1; }
  echo "both complete runs accepted, all damaged logs rejected"
}

# A missing expression must never turn the runner's exit record into a test result.
pass_selftest() {
  local log="$1/pass.log" c want got body re fail status
  for c in complete backref no-pattern no-failure-pattern invalid-failure footer footer-only \
           failed sanitizer no-summary empty zero missing nonzero; do
    want=FAILED body='ALL PASSED' re='^ALL PASSED$' fail='^FAIL' status=0
    case $c in
      complete) want=PASSED ;;
      backref) body='ALL PASSED: 4 of 4'; re='^ALL PASSED: ([0-9]+) of \1$'; want=PASSED ;;
      no-pattern) re='' ;;
      no-failure-pattern) fail='' ;;
      invalid-failure) fail='[' ;;
      footer) re='^== exit ' ;;
      footer-only) re='.*'; body='' ;;
      failed) body='FAIL: audio\nALL PASSED' ;;
      sanitizer) body='runtime error: test\nALL PASSED' ;;
      no-summary) body='just started' ;;
      empty) body='' ;;
      zero) body='ALL PASSED: 0 tests'; re='^ALL PASSED:' ;;
      missing) status='' ;;
      nonzero) status=1 ;;
    esac
    printf '%b' "$body" > "$log" || return 1
    if [ -n "$body" ]; then printf '\n' >> "$log" || return 1; fi
    if [ -n "$status" ]; then printf '== exit %s after 2 s\n' "$status" >> "$log" || return 1; fi
    got=$(rg_pass "$log" "$re" "$fail" 2> "$1/$c.err")
    if [ "$(rg_say "$got")" != "$want" ]; then echo "$c wanted $want, got $got"; return 1; fi
    if [ "$c" != invalid-failure ] && [ -s "$1/$c.err" ]; then echo "$c wrote diagnostics"; return 1; fi
  done
  echo "accepted 2 summaries and rejected 12 invalid inputs"
}

# A runner told its stages by name ends with an error unless every check passed, and does not go on after that.
# The lines of the example are indented: run_partitions.py reads the declarations of a runner at the first column.
named_selftest() {
  local D=$1 c want got rc
  cat > "$D/run-example.sh" << EXAMPLE || return 1
 . "$RG_LIB/regress.sh"
 rg_init example
 stage_good() { rg_item good PASSED fine; }
 stage_failed() { rg_item failed-a FAILED broken; rg_item failed-b PASSED fine; }
 stage_missing() { rg_item missing NOT-RUN "no input"; }
 stage_silent() { :; }
 stage_error() { rg_item error PASSED fine; return 3; }
 stage_after() { rg_item after PASSED fine; }
 rg_main "good failed missing silent error after" "\$@"
EXAMPLE
  for c in good:0:1 good,after:0:2 failed,after:1:2 missing,after:1:1 silent,after:1:0 error,after:1:1 none:2:0; do
    want=${c#*:} c=${c%%:*}
    # shellcheck disable=SC2086
    REGRESS_WORK=$D/work bash "$D/run-example.sh" ${c//,/ } > "$D/example.log" 2>&1
    rc=$?
    got=$rc:$(grep -c '^REGRESS-ITEM ' "$D/example.log")
    [ "$got" = "$want" ] || { echo "$c wanted $want, got $got"; return 1; }
    [ "$rc" != 1 ] || grep -q '^REGRESS-VERDICT FAILED$' "$D/example.log" || { echo "$c failed without a verdict"; return 1; }
  done
  echo "2 lists of good stages accepted, 4 stages that did not pass stopped the run, and an unknown one was refused"
}

stage_harness() {
  local L=$RG_W/logs/verdict-selftest.log D=$RG_W/harness v c want got l
  rg_log "$L" $RG_PY "$RG_LIB/regress_verdict.py" --selftest
  v=$(rg_pass "$L" '^regress_verdict selftest: [0-9]+ cases, 0 wrong$' '^selftest case')
  rg_item verdict-selftest "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_fresh "$D"
  printf '  FAIL 2a its own\n== exit 1 after 0 s\n' > "$D/own.log"
  printf '  FAIL 1a another\n== exit 1 after 0 s\n' > "$D/other.log"
  printf '  FAIL 2a its own\n== exit 134 after 0 s\n' > "$D/signal.log"
  printf '  FAIL 2a its own\nx.c:1:1: runtime error: index out of bounds\n== exit 1 after 0 s\n' > "$D/sanitizer.log"
  for c in own:PASSED other:FAILED signal:FAILED sanitizer:FAILED; do
    want=${c#*:} c=${c%%:*}
    got=$(rg_fails "$D/$c.log" 1 '^  FAIL ' '^  FAIL 2[a-h] ')
    if [ "$(rg_say "$got")" = "$want" ]; then rg_item rg_fails.$c PASSED "$got"; else rg_item rg_fails.$c FAILED "not $want: $got"; fi
  done
  for l in 'none:passed: 0, failed: 0, not run: 0' 'none:0 checks passed' 'ran:passed: 12, failed: 0, not run: 0' \
           'ran:MKIMAGE: 15 checks passed, 0 failed'; do
    want=${l%%:*} l=${l#*:}
    if rg_none "$l"; then got=none; else got=ran; fi
    c=$(echo "$l" | tr -c 'A-Za-z0-9\n' '-' | cut -c1-24)
    if [ "$got" = "$want" ]; then rg_item rg_none.$c PASSED "'$l': $got"; else rg_item rg_none.$c FAILED "'$l': $got, not $want"; fi
  done
  if got=$(pass_selftest "$D"); then rg_item rg_pass PASSED "$got"
  else rg_item rg_pass FAILED "unexpected verdict: $got"; fi
  if got=$(exact_selftest "$D"); then rg_item rg_exact_checks PASSED "$got"
  else rg_item rg_exact_checks FAILED "unexpected verdict: $got"; fi
  if got=$(named_selftest "$D"); then rg_item rg_main.stages PASSED "$got"
  else rg_item rg_main.stages FAILED "$got"; fi
  L=$RG_W/logs/partitions.log
  rg_log "$L" $RG_PY "$RG_LIB/test_partitions.py"
  if [ "$(rg_exit "$L")" = 0 ] && grep -q -x OK "$L" && got=$(grep -E '^Ran [1-9][0-9]* tests? in ' "$L"); then
    rg_item partitions PASSED "${got% in *}"
  else rg_item partitions FAILED "$(rg_last "$L")"; fi
  L=$RG_W/logs/census.log
  rg_log "$L" $RG_PY "$RG_LIB/test_census.py"
  if [ "$(rg_exit "$L")" = 0 ] && grep -q -x OK "$L" && got=$(grep -E '^Ran [1-9][0-9]* tests? in ' "$L"); then
    rg_item census PASSED "${got% in *}"
  else rg_item census FAILED "$(rg_last "$L")"; fi
  rg_rm "$D"
}

stage_mkimage() {
  local T=$RG_W/mkimage/tree P=$RG_W/mkimage/before L v
  [ -d "${REGRESS_LE_BUILD:-}/toolchain/bin" ] || { rg_item mkimage FAILED "no build folder (REGRESS_LE_BUILD)"; return 1; }
  rg_le_tree "$T" scripts/mkimage projects/Generic/config/ovf.template \
    packages/sysutils/hades-update-channel/scripts/release-serial.sh
  L=$RG_W/logs/mkimage.log
  rg_log "$L" bash "$HERE/mkimage_test.sh" "$REGRESS_LE_BUILD" "$T/scripts/mkimage" "$T"
  v=$(rg_pass "$L" '^MKIMAGE: [0-9]+ checks passed, 0 failed$' '^  FAIL ')
  rg_item mkimage "$(rg_say "$v")" "$(rg_rest "$v")"
  before "$P" scripts/mkimage || { rg_item mkimage.before FAILED "no scripts/mkimage at $BEFORE"; return 1; }
  L=$RG_W/logs/mkimage.before.log
  rg_log "$L" bash "$HERE/mkimage_test.sh" "$REGRESS_LE_BUILD" "$P/scripts/mkimage" "$T"
  v=$(rg_fails "$L" 11 '^  FAIL ' '^  FAIL (1[hj]|2[a-i]) ')
  rg_item mkimage.before "$(rg_say "$v")" "$(rg_rest "$v") (the mkimage of $BEFORE)"
  rg_rm "$RG_W/mkimage"
}

stage_serial() {
  local T=$RG_W/serial/tree P=$RG_W/serial/before L v
  rg_le_tree "$T" scripts/image
  L=$RG_W/logs/serial.log
  rg_log "$L" bash "$HERE/serial_test.sh" "$T/scripts/image"
  v=$(rg_pass "$L" '^SERIAL: [0-9]+ checks passed, 0 failed$' '^  FAIL ')
  rg_item serial "$(rg_say "$v")" "$(rg_rest "$v")"
  before "$P" scripts/image || { rg_item serial.before FAILED "no scripts/image at $BEFORE"; return 1; }
  L=$RG_W/logs/serial.before.log
  rg_log "$L" bash "$HERE/serial_test.sh" "$P/scripts/image"
  v=$(rg_fails "$L" 2 '^  FAIL ' '^  FAIL [12] ')
  rg_item serial.before "$(rg_say "$v")" "$(rg_rest "$v") (the scripts/image of $BEFORE)"
  rg_rm "$RG_W/serial"
}

stage_firewall() {
  local T=$RG_W/firewall/tree P=$RG_W/firewall/before L v I=packages/network/iptables
  [ -x "$SYS/usr/sbin/xtables-nft-multi" ] || { rg_item firewall FAILED "no iptables in the system tree $SYS"; return 1; }
  rg_le_tree "$T" $I/scripts/iptables_helper $I/system.d/iptables.service
  L=$RG_W/logs/firewall.log
  rg_log "$L" bash "$HERE/firewall_test.sh" "$SYS" "$T/$I/scripts/iptables_helper" "$T/$I/system.d/iptables.service"
  v=$(rg_pass "$L" '^FIREWALL: [0-9]+ checks passed, 0 failed$' '^  FAIL ')
  rg_item firewall "$(rg_say "$v")" "$(rg_rest "$v")"
  before "$P" $I/scripts/iptables_helper $I/system.d/iptables.service ||
    { rg_item firewall.before FAILED "no iptables_helper at $BEFORE"; return 1; }
  L=$RG_W/logs/firewall.before.log
  rg_log "$L" bash "$HERE/firewall_test.sh" "$SYS" "$P/$I/scripts/iptables_helper" "$P/$I/system.d/iptables.service"
  v=$(rg_fails "$L" 6 '^  FAIL ' '^  FAIL ((custom-v4-only|custom-v6-refused|custom-both-refused|nothing-loads): |the journal says why|iptables\.service is ordered)')
  rg_item firewall.before "$(rg_say "$v")" "$(rg_rest "$v") (the helper and the unit of $BEFORE)"
  rg_rm "$RG_W/firewall"
}

stage_autoshare() {
  local D=$RG_W/autoshare T=$RG_W/autoshare/tree P=$RG_W/autoshare/before L v S=packages/network/samba/scripts/samba-config
  local AT=$HERE/../samba/autoshare_test.sh
  [ -x "$SYS/usr/bin/testparm" ] || { rg_item autoshare FAILED "no testparm in the system tree $SYS"; return 1; }
  rg_le_tree "$T" $S
  before "$P" $S || { rg_item autoshare FAILED "no samba-config at $BEFORE"; return 1; }
  L=$RG_W/logs/autoshare.log
  rg_log "$L" env WORK="$D/w" bash "$AT" "$SYS" "$T/$S" "$P/$S"
  v=$(rg_pass "$L" '^VERDICT: PASS$' '^VERDICT: FAIL')
  rg_item autoshare "$(rg_say "$v")" "$(rg_rest "$v"); $(grep -a -c '^  ok ' "$L") passes, the reference the samba-config of $BEFORE"
  # the mutants: one that writes nothing, one that ends with an error after writing all
  printf '#!/bin/sh\nexit 0\n' > "$D/nothing"
  sed 's/^exit 0$/exit 1/' "$T/$S" > "$D/fails"
  if cmp -s "$T/$S" "$D/fails"; then
    rg_item autoshare.mut.fails FAILED "samba-config has no 'exit 0' line to change"
  else
    L=$RG_W/logs/autoshare.mut.fails.log
    rg_log "$L" env WORK="$D/w" bash "$AT" "$SYS" "$D/fails"
    v=$(rg_fails "$L" 3 '^  FAIL ' '^  FAIL (plain|names|break): samba-config ended with status 1$')
    rg_item autoshare.mut.fails "$(rg_say "$v")" "$(rg_rest "$v")"
  fi
  L=$RG_W/logs/autoshare.mut.nothing.log
  rg_log "$L" env WORK="$D/w" bash "$AT" "$SYS" "$D/nothing"
  v=$(rg_fails "$L" 3 '^  FAIL ' '^  FAIL (plain|names|break): no test-(plain|names|break)\.conf$')
  rg_item autoshare.mut.nothing "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$D"
}

stage_sambaguest() {
  local D=$RG_W/sambaguest T=$RG_W/sambaguest/tree P=$RG_W/sambaguest/before L v m ids old new S=packages/network/samba/scripts/samba-config
  local GT=$HERE/../samba/guest_test.sh
  [ -x "$SYS/usr/sbin/smbd" ] && [ -x "$SYS/usr/bin/smbclient" ] ||
    { rg_item sambaguest FAILED "no smbd or smbclient in the system tree $SYS"; return 1; }
  rg_le_tree "$T" $S
  before "$P" $S || { rg_item sambaguest FAILED "no samba-config at $BEFORE"; return 1; }
  L=$RG_W/logs/sambaguest.log
  rg_log "$L" env WORK="$D/w" bash "$GT" "$SYS" "$T/$S" "$P/$S"
  v=$(rg_pass "$L" '^GUEST: 25 checks passed, 0 failed$' '^  FAIL ')
  rg_item sambaguest "$(rg_say "$v")" "$(rg_rest "$v"), the reference the samba-config of $BEFORE"
  # the samba-config of BEFORE: every share open without a password, no login made, no SAMBA_GUEST_ALL
  L=$RG_W/logs/sambaguest.before.log
  rg_log "$L" env WORK="$D/w" bash "$GT" "$SYS" "$P/$S" "$P/$S"
  v=$(rg_fails "$L" 13 '^  FAIL ' '^  FAIL (4b|5|7|8b|9|10|11|12|16|17|18|21|22) ')
  rg_item sambaguest.before "$(rg_say "$v")" "$(rg_rest "$v") (the samba-config of $BEFORE)"
  # the mutants of the tree's samba-config, three lines each: <name> <the checks that must fail, and they only>, a line
  # of samba-config, and the line in its place. "where" judges a path by its name, not by where it leads: the drive,
  # whose share is a link under /media, is no longer of media (5, 6, 9), and a link out of the media is (10, 11)
  while read -r m ids && IFS= read -r old && IFS= read -r new; do
    if ! O="$old" N="$new" awk '$0 == ENVIRON["O"] { print ENVIRON["N"]; n++; next } { print } END { exit n != 1 }' \
         "$T/$S" > "$D/mut-$m"; then
      rg_item sambaguest.mut.$m FAILED "samba-config has no line '$old' to change"; continue
    fi
    L=$RG_W/logs/sambaguest.mut.$m.log
    rg_log "$L" env WORK="$D/w" bash "$GT" "$SYS" "$D/mut-$m" "$P/$S"
    v=$(rg_fails "$L" "$(printf '%s\n' "$ids" | tr '|' '\n' | wc -l)" '^  FAIL ' "^  FAIL ($ids) ")
    rg_item sambaguest.mut.$m "$(rg_say "$v")" "$(rg_rest "$v")"
  done <<'MUT'
secure 1|12|13|15|16|16b|17|20
    if [ "${SAMBA_SECURE}" = "true" ] ; then
    if false ; then
off 2
if [ -f ${SMB_SERVICECONF} -a ! -f /storage/.cache/services/samba.disabled ]; then
if true; then
all 3|4a|14|19
  if [ "${SAMBA_SECURE}" = "false" -a "${SAMBA_GUEST_ALL}" = "true" ] ; then
  if false ; then
where 5|6|9|10|11
  p=$(readlink -f -- "$1" 2>/dev/null) || return 1
  p=$1
inherit 10|11
      name = substr($0, 2, length($0) - 2); gok = g_ok; gonly = g_only; path = g_path
      name = substr($0, 2, length($0) - 2); gok = "No"; gonly = "No"; path = g_path
guestonly 10|11
    printf '[%s]\n  guest ok = no\n  guest only = no\n\n' "${name}" >> "$1"
    printf '[%s]\n  guest ok = no\n\n' "${name}" >> "$1"
migrate 4a|4b
      [ "${profile}" = libreelec ] && SAMBA_GUEST_ALL=true
      :
failclosed 12
        SAMBA_SECURE=true
        :
encoff 16|18|22
    if ! encrypt_shares ${SMB_TMP} ${SAMBA_ENCRYPT}; then
    if false; then
encguest 18|19
  if [ "${SAMBA_ENCRYPT}" = "required" ] && [ "${SAMBA_SECURE}" = "true" ]; then
  if [ "${SAMBA_ENCRYPT}" = "required" ]; then
encsession 16b
    global_encrypt ${SMB_TMP} default
    global_encrypt ${SMB_TMP} desired
encmax 17
  [ "${SAMBA_ENCRYPT}" = "required" ] && SAMBA_MAXPROTOCOL=SMB3
  :
encline 16|17|18|21
      if (k == "smbencrypt" || k == "serversmbencrypt")
      if (0)
encown 22
    [ -z "${enc}" ] || [ "${level}" = required ] || continue
    :
MUT
  rg_rm "$D"
}

stage_diagfilter() {
  local T=$RG_W/diagfilter/tree P=$RG_W/diagfilter/before L v SD=packages/sysutils/hades-diag/scripts PK=packages/mediacenter/kodi/scripts/pastekodi
  [ -x "$SYS/usr/bin/busybox" ] || { rg_item diagfilter FAILED "no busybox in the system tree $SYS"; return 1; }
  rg_le_tree "$T" $SD $PK
  L=$RG_W/logs/diagfilter.log
  rg_log "$L" bash "$HERE/diag_filter_test.sh" "$SYS" "$T/$SD" "$T/$PK"
  v=$(rg_pass "$L" '^DIAGFILTER: [0-9]+ checks passed, 0 failed$' '^  FAIL ')
  rg_item diagfilter "$(rg_say "$v")" "$(rg_rest "$v")"
  L=$RG_W/logs/diag-startup.log
  rg_log "$L" python3 -IB "$HERE/startup_display_test.py" "$SYS" "$T/$SD/collect.sh"
  v=$(rg_pass "$L" '^STARTUP DISPLAY PASSED$')
  rg_item diagfilter.startup "$(rg_say "$v")" "$(rg_rest "$v")"
  before "$P" $SD $PK || { rg_item diagfilter.before FAILED "no hades-diag or pastekodi at $BEFORE"; return 1; }
  L=$RG_W/logs/diagfilter.before.log
  rg_log "$L" bash "$HERE/diag_filter_test.sh" "$SYS" "$P/$SD" "$P/$PK"
  v=$(rg_fails "$L" 12 '^  FAIL ' '^  FAIL (1a|1b|2a|2b|3b|3c|4a|4b|4d|5a|5b|5e) ')
  rg_item diagfilter.before "$(rg_say "$v")" "$(rg_rest "$v") (the filter and pastekodi of $BEFORE)"
  # the filter without its look for the names of 5, for the profiles that are a plain word, for who an account is of and
  # for a share with no kind of address, and with one that takes a title, a folder of the system or its own users for
  # what they are not
  while IFS=@ read -r m old new n ids; do
    rm -rf -- "${P:?}"; cp -r "$T" "$P"
    python3 -I - "$P/$SD/redact-ids.awk" "$old" "$new" <<'PY' || { rg_item "diagfilter.$m" FAILED "its line is not in the filter"; continue; }
import sys
p, old, new = sys.argv[1:]
s = open(p, encoding='utf-8').read()
if s.count(old) != 1: sys.exit(1)
open(p, 'w', encoding='utf-8').write(s.replace(old, new))
PY
    L=$RG_W/logs/diagfilter.$m.log
    rg_log "$L" bash "$HERE/diag_filter_test.sh" "$SYS" "$P/$SD" "$P/$PK"
    v=$(rg_fails "$L" "$n" '^  FAIL ' "^  FAIL ($ids) ")
    rg_item "diagfilter.$m" "$(rg_say "$v")" "$(rg_rest "$v")"
  done <<'MUT'
nonames@	if (some) s = named(s)@	;@2@5a|5b
noprofiles@	if (NPW && index(s, "rofile"))@	if (0)@2@5a|5b
noaccount@		if (index(s, "{")) s = account(s)@		;@2@5a|5b
nonetpath@	if (index(s, "//") || index(s, "\\\\")) s = netpath(s)@	;@2@5a|5b
emptytitle@		if (v == "" || ismarker(v) || (index(m@		if (ismarker(v) || (index(m@1@5c
systempath@ || h ~ /^(usr|etc|@ || h ~ /^(@1@5c
systemuser@([0-9]+|root|nobody|@([0-9]+|nobody|@1@5c
twice@		if (v ~ /^ *$/ || ismarker(v) || tolower(v) == "localhost") continue@		if (v ~ /^ *$/) continue@1@5d
MUT
  rg_rm "$RG_W/diagfilter"
}

stage_diagstate() {
  local T=$RG_W/diagstate/tree M=$RG_W/diagstate/mut L v m old new ids SD=packages/sysutils/hades-diag/scripts
  [ -x "$SYS/usr/bin/busybox" ] || { rg_item diagstate FAILED "no busybox in the system tree $SYS"; return 1; }
  rg_le_tree "$T" $SD
  L=$RG_W/logs/diagstate.log
  rg_log "$L" bash "$HERE/diag_state_test.sh" "$SYS/usr/bin/busybox" "$T/$SD/state.sh"
  v=$(rg_pass "$L" '^DIAGSTATE: 4 checks passed, 0 failed$' '^  FAIL ')
  rg_item diagstate "$(rg_say "$v")" "$(rg_rest "$v")"
  # the mutants, <name>@<what is in it once>@<what takes its place>@<how many checks fail>@<which, and they only>: a phone
  # with its name, a password of digits said as a number, any text said, a setting as it came that is listed, an
  # encrypted storage said not to be, and what GRUB says of the screen with the first bytes of its variable
  while IFS=@ read -r m old new n ids; do
    rg_fresh "$M"
    python3 -I - "$T/$SD/state.sh" "$M/state.sh" "$old" "$new" <<'PY' || { rg_item "diagstate.mut.$m" FAILED "its text is not in state.sh once"; continue; }
import sys
a, b, old, new = sys.argv[1:]
s = open(a, encoding='utf-8').read()
if s.count(old) != 1: sys.exit(1)
open(b, 'w', encoding='utf-8').write(s.replace(old, new))
PY
    L=$RG_W/logs/diagstate.mut.$m.log
    rg_log "$L" bash "$HERE/diag_state_test.sh" "$SYS/usr/bin/busybox" "$M/state.sh"
    v=$(rg_fails "$L" "$n" '^  FAIL ' "^  FAIL $ids ")
    rg_item "diagstate.mut.$m" "$(rg_say "$v")" "$(rg_rest "$v")"
  done <<'MUT'
names@n[$3]++; t++@n[$3]++; t++; print $NF@1@1
digits@ && id !~ /(pin|password|token|name|user|address|server|workgroup|uuid|confirmed|folder|path)$/@@2@[13]
texts@(id in text && v != "\001")@(v != "\001")@2@[13]
asitcame@ && !/default="true"/@@1@3
notencrypted@echo "encrypted storage: ${crypt:-no}"@echo "encrypted storage: no"@1@2
attributes@tail -c +5 "$f"@cat "$f"@1@2
MUT
  rg_rm "$RG_W/diagstate"
}

stage_savedstarts() {
  local T=$RG_W/savedstarts/tree M=$RG_W/savedstarts/mut L v m f old new ids SD=packages/sysutils/hades-diag/scripts
  [ -x "$SYS/usr/bin/busybox" ] || { rg_item savedstarts FAILED "no busybox in the system tree $SYS"; return 1; }
  rg_le_tree "$T" $SD
  L=$RG_W/logs/savedstarts.log
  rg_log "$L" bash "$HERE/saved_starts_test.sh" "$SYS" "$T/$SD"
  v=$(rg_pass "$L" '^SAVED: 5 checks passed, 0 failed$' '^  FAIL ')
  rg_item savedstarts "$(rg_say "$v")" "$(rg_rest "$v")"
  # the mutants: <name>|<script>|<a line of it>|<the line in its place>|<the checks that must fail, and they only>. A reader
  # with a FILTERED of its own, and a reader that takes the folders of every filter
  while IFS='|' read -r m f old new ids; do
    rg_fresh "$M"; cp -a "$T/$SD/." "$M/"
    if ! O="$old" N="$new" awk '$0 == ENVIRON["O"] { print ENVIRON["N"]; n++; next } { print } END { exit n != 1 }' \
         "$T/$SD/$f" > "$M/$f"; then
      rg_item savedstarts.mut.$m FAILED "$f has no line '$old' to change"; continue
    fi
    L=$RG_W/logs/savedstarts.mut.$m.log
    rg_log "$L" bash "$HERE/saved_starts_test.sh" "$SYS" "$M"
    v=$(rg_fails "$L" "$(printf '%s\n' "$ids" | tr '|' '\n' | wc -l)" '^  FAIL ' "^  FAIL ($ids) ")
    rg_item savedstarts.mut.$m "$(rg_say "$v")" "$(rg_rest "$v")"
  done <<'MUT'
report|report.sh|. $L/folder.sh|FILTERED=4|1|2
tousb|to-usb.sh|. /usr/lib/hades-diag/folder.sh|FILTERED=4|1|4
reportall|report.sh|    if [ "$(cat "$D/$f/.filtered" 2>/dev/null)" != "$FILTERED" ]; then|    if false; then|3
tousball|to-usb.sh|    [ -d "$f" ] && [ "$(cat "$f/.filtered" 2>/dev/null)" = "$FILTERED" ] && return 0|    [ -d "$f" ] && return 0|5
MUT
  rg_rm "$RG_W/savedstarts"
}

stage_autorun() {
  local T=$RG_W/autorun/tree D=packages/sysutils/hades-autorun L=$RG_W/logs/autorun.log v m
  [ -d "$SYS/usr/share/kodi" ] || { rg_item autorun FAILED "no system tree at $SYS"; return 1; }
  rg_le_tree "$T" packages projects
  [ -f "$T/$D/scripts/hades-autorun" ] || { rg_item autorun FAILED "no hades-autorun at $REGRESS_LE_REF"; return 1; }
  rg_log "$L" $RG_PY "$HERE/autorun_test.py" "$T/$D" "$SYS" "$T"
  v=$(rg_pass "$L" '^ALL PASSED: [1-9][0-9]* checks$' '^FAIL ')
  rg_item autorun "$(rg_say "$v")" "$(rg_rest "$v") ($(grep -c '^ok ' "$L") ok)"
  for m in $(sed -n "s/^    ('\([PST][0-9]*\)', .*/\1/p" "$HERE/autorun_test.py"); do
    if grep -a -q "^mutation $m caught" "$L"; then rg_item autorun.mut.$m PASSED "$(grep -a -m1 "^mutation $m caught" "$L" | cut -c1-150)"
    else rg_item autorun.mut.$m FAILED "$(grep -a -m1 "^MUTATION $m " "$L" || echo 'no line of it')"; fi
  done
  rg_rm "$RG_W/autorun"
}

stage_nfsdiscovery() {
  local D=$RG_W/nfsdiscovery L=$RG_W/logs/nfsdiscovery.log v
  [ -n "${REGRESS_LE_BUILD:-}" ] || { rg_item nfsdiscovery FAILED "no build folder"; return 1; }
  rg_fresh "$D"
  rg_le_tree "$D/tree" packages/network/libnfs ||
    { rg_item nfsdiscovery FAILED "no libnfs recipe"; return 1; }
  rg_log "$L" $RG_PY "$HERE/nfs_discovery.py" "$REGRESS_LE_BUILD" "$D/tree/packages/network/libnfs" "$D"
  v=$(rg_pass "$L" '^PASS: 5 local NFS discovery cases$')
  rg_item nfsdiscovery "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$D"
  [ "$(rg_say "$v")" = PASSED ]
}

stage_avahi() {
  local D=$RG_W/avahi Q=packages/network/avahi L ver sha tb p v
  ver=$(rg_pkgvar $Q PKG_VERSION); sha=$(rg_pkgvar $Q PKG_SHA256)
  tb=$(rg_source avahi "avahi-$ver.tar.gz") && [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] ||
    { rg_item avahi FAILED "no avahi-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 1; }
  rg_le_tree "$D/tree" $Q/patches || { rg_item avahi FAILED "no patches in the recipe"; return 1; }
  rg_fresh "$D/src"
  tar -xf "$tb" --strip-components=1 -C "$D/src" || { rg_item avahi FAILED "cannot unpack $tb"; return 1; }
  for p in "$D/tree/$Q/patches"/*.patch; do
    patch -d "$D/src" -p1 -F0 -s -f --no-backup-if-mismatch < "$p" ||
      { rg_item avahi FAILED "$(basename "$p") does not apply"; return 1; }
  done
  L=$RG_W/logs/avahi.log
  rg_log "$L" bash "$HERE/avahi_sched_test.sh" "$D/src" "$D/out"
  v=$(rg_pass "$L" '^AVAHI: 11 checks passed, 0 failed$' '^  FAIL ')
  rg_item avahi "$(rg_say "$v")" "$(rg_rest "$v")"
  patch -d "$D/src" -R -p1 -F0 -s -f --no-backup-if-mismatch < "$(echo "$D/tree/$Q/patches"/avahi-9053-*.patch)" ||
    { rg_item avahi.before FAILED "avahi-9053 cannot be taken out"; return 1; }
  L=$RG_W/logs/avahi.before.log
  rg_log "$L" bash "$HERE/avahi_sched_test.sh" "$D/src" "$D/before"
  v=$(rg_fails "$L" 3 '^  FAIL ' '^  FAIL 7[abc] ')
  rg_item avahi.before "$(rg_say "$v")" "$(rg_rest "$v")"
  # and what the other programs of the system bus can do to it
  [ -n "${REGRESS_LE_BUILD:-}" ] || { rg_item avahi.bus FAILED "no build folder (REGRESS_LE_BUILD)"; return 1; }
  L=$RG_W/logs/avahi.bus.log
  rg_log "$L" bash "$HERE/avahi_dbus_test.sh" "$D/src" "$D/bus" "$REGRESS_LE_BUILD" "$SYS"
  v=$(rg_pass "$L" '^AVAHI-DBUS: 3 checks passed, 0 failed$' '^  FAIL ')
  rg_item avahi.bus "$(rg_say "$v")" "$(rg_rest "$v")"
  for p in 9056 9055; do
    patch -d "$D/src" -R -p1 -F0 -s -f --no-backup-if-mismatch < "$(echo "$D/tree/$Q/patches"/avahi-$p-*.patch)" ||
      { rg_item avahi.bus.before FAILED "avahi-$p cannot be taken out"; return 1; }
  done
  L=$RG_W/logs/avahi.bus.before.log
  rg_log "$L" bash "$HERE/avahi_dbus_test.sh" "$D/src" "$D/busbefore" "$REGRESS_LE_BUILD" "$SYS"
  v=$(rg_fails "$L" 5 '^  FAIL ' '^  FAIL (3[abc]|4[bc]) ')
  rg_item avahi.bus.before "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$D"
}

stage_dhcp() {
  local D=$RG_W/dhcp Q=packages/network/connman L ver sha tb p v
  [ -n "${REGRESS_LE_BUILD:-}" ] || { rg_item dhcp FAILED "no build folder (REGRESS_LE_BUILD)"; return 1; }
  ver=$(rg_pkgvar $Q PKG_VERSION); sha=$(rg_pkgvar $Q PKG_SHA256)
  tb=$(rg_source connman "connman-$ver.tar.gz") && [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] ||
    { rg_item dhcp FAILED "no connman-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 1; }
  rg_le_tree "$D/tree" $Q/patches || { rg_item dhcp FAILED "no patches in the recipe"; return 1; }
  rg_fresh "$D/src"
  tar -xf "$tb" --strip-components=1 -C "$D/src" || { rg_item dhcp FAILED "cannot unpack $tb"; return 1; }
  for p in "$D/tree/$Q/patches"/*.patch; do
    patch -d "$D/src" -p1 -F0 -s -f --no-backup-if-mismatch < "$p" ||
      { rg_item dhcp FAILED "$(basename "$p") does not apply"; return 1; }
  done
  cp -a "$D/src" "$D/srcbefore"
  patch -d "$D/srcbefore" -R -p1 -F0 -s -f --no-backup-if-mismatch < "$(echo "$D/tree/$Q/patches"/connman-9004-*.patch)" ||
    { rg_item dhcp.before FAILED "connman-9004 cannot be taken out"; return 1; }
  # (each waits for the 35 s of a server that nobody hears: both at once)
  L=$RG_W/logs/dhcp.log
  rg_log "$L" bash "$HERE/dhcp_reboot_test.sh" "$D/src" "$D/out" "$REGRESS_LE_BUILD" "$SYS" &
  rg_log "$RG_W/logs/dhcp.before.log" bash "$HERE/dhcp_reboot_test.sh" "$D/srcbefore" "$D/before" "$REGRESS_LE_BUILD" "$SYS"
  wait $!
  v=$(rg_pass "$L" '^PASSED: 0 failed of 5 checks$' '^FAIL: ')
  rg_item dhcp "$(rg_say "$v")" "$(rg_rest "$v")"
  v=$(rg_fails "$RG_W/logs/dhcp.before.log" 2 '^FAIL: ' '^FAIL: (released|deaf): ')
  rg_item dhcp.before "$(rg_say "$v")" "$(rg_rest "$v")"
  # with the same source: iwd is not told, at a start, to forget the network that it connects to
  L=$RG_W/logs/wifi.log
  rg_log "$L" bash "$HERE/wifi_autoconnect_test.sh" "$D/src" "$D/wifi" "$REGRESS_LE_BUILD" "$SYS"
  v=$(rg_pass "$L" '^PASSED: 0 failed of 11 checks$' '^FAIL: ')
  rg_item dhcp.wifi "$(rg_say "$v")" "$(rg_rest "$v")"
  patch -d "$D/src" -R -p1 -F0 -s -f --no-backup-if-mismatch < "$(echo "$D/tree/$Q/patches"/connman-9005-*.patch)" ||
    { rg_item dhcp.wifi.before FAILED "connman-9005 cannot be taken out"; return 1; }
  L=$RG_W/logs/wifi.before.log
  rg_log "$L" bash "$HERE/wifi_autoconnect_test.sh" "$D/src" "$D/wifibefore" "$REGRESS_LE_BUILD" "$SYS"
  v=$(rg_fails "$L" 5 '^FAIL: ' '^FAIL: (start, |turned )')
  rg_item dhcp.wifi.before "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$D"
}

stage_twointerfaces() {
  local D=$RG_W/twointerfaces Q=packages/network/connman C=packages/linux/sysctl.d L ver sha tb p v
  [ -n "${REGRESS_LE_BUILD:-}" ] || { rg_item twointerfaces FAILED "no build folder (REGRESS_LE_BUILD)"; return 1; }
  ver=$(rg_pkgvar $Q PKG_VERSION); sha=$(rg_pkgvar $Q PKG_SHA256)
  tb=$(rg_source connman "connman-$ver.tar.gz") && [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] ||
    { rg_item twointerfaces FAILED "no connman-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 1; }
  rg_le_tree "$D/tree" $Q/patches $C || { rg_item twointerfaces FAILED "no patches in the recipe"; return 1; }
  rg_fresh "$D/src"
  tar -xf "$tb" --strip-components=1 -C "$D/src" || { rg_item twointerfaces FAILED "cannot unpack $tb"; return 1; }
  for p in "$D/tree/$Q/patches"/*.patch; do
    patch -d "$D/src" -p1 -F0 -s -f --no-backup-if-mismatch < "$p" ||
      { rg_item twointerfaces FAILED "$(basename "$p") does not apply"; return 1; }
  done
  L=$RG_W/logs/twointerfaces.log
  rg_log "$L" bash "$HERE/two_interfaces_test.sh" "$D/src" "$D/out" "$REGRESS_LE_BUILD" "$SYS" "$D/tree/$C/network.conf"
  v=$(rg_pass "$L" '^PASSED: 0 failed of 11 checks$' '^FAIL ')
  rg_item twointerfaces "$(rg_say "$v")" "$(rg_rest "$v")"
  sed '/arp_/d' "$D/tree/$C/network.conf" > "$D/network.conf"
  L=$RG_W/logs/twointerfaces.arp.log
  rg_log "$L" bash "$HERE/two_interfaces_test.sh" "$D/src" "$D/arp" "$REGRESS_LE_BUILD" "$SYS" "$D/network.conf"
  v=$(rg_fails "$L" 2 '^FAIL ' '^FAIL [34]: ')
  rg_item twointerfaces.arp "$(rg_say "$v")" "$(rg_rest "$v")"
  patch -d "$D/src" -R -p1 -F0 -s -f --no-backup-if-mismatch < "$(echo "$D/tree/$Q/patches"/connman-9006-*.patch)" ||
    { rg_item twointerfaces.before FAILED "connman-9006 cannot be taken out"; return 1; }
  L=$RG_W/logs/twointerfaces.before.log
  rg_log "$L" bash "$HERE/two_interfaces_test.sh" "$D/src" "$D/before" "$REGRESS_LE_BUILD" "$SYS" "$D/tree/$C/network.conf"
  v=$(rg_fails "$L" 4 '^FAIL ' '^FAIL [2579]: ')
  rg_item twointerfaces.before "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$D"
}

stage_mountpoints() {
  local D=$RG_W/mountpoints Q=packages/sysutils/udevil L ver sha tb p v
  [ -n "${REGRESS_LE_BUILD:-}" ] || { rg_item mountpoints FAILED "no build folder (REGRESS_LE_BUILD)"; return 1; }
  ver=$(rg_pkgvar $Q PKG_VERSION); sha=$(rg_pkgvar $Q PKG_SHA256)
  tb=$(rg_source udevil "udevil-$ver.tar.gz") && [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] ||
    { rg_item mountpoints FAILED "no udevil-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 1; }
  rg_le_tree "$D/tree" $Q || { rg_item mountpoints FAILED "no recipe"; return 1; }
  rg_fresh "$D/src"
  tar -xf "$tb" --strip-components=1 -C "$D/src" || { rg_item mountpoints FAILED "cannot unpack $tb"; return 1; }
  for p in "$D/tree/$Q/patches"/*.patch; do
    patch -d "$D/src" -p1 -F0 -s -f --no-backup-if-mismatch < "$p" ||
      { rg_item mountpoints FAILED "$(basename "$p") does not apply"; return 1; }
  done
  L=$RG_W/logs/mountpoints.log
  rg_log "$L" bash "$HERE/mount_points_test.sh" "$D/src" "$D/out" "$REGRESS_LE_BUILD" "$SYS" "$D/tree/$Q/config/udevil.conf"
  v=$(rg_pass "$L" '^MOUNT-POINTS: 5 checks passed, 0 failed$' '^  FAIL ')
  rg_item mountpoints "$(rg_say "$v")" "$(rg_rest "$v")"
  patch -d "$D/src" -R -p1 -F0 -s -f --no-backup-if-mismatch < "$(echo "$D/tree/$Q/patches"/udevil-9002-*.patch)" ||
    { rg_item mountpoints.before FAILED "udevil-9002 cannot be taken out"; return 1; }
  L=$RG_W/logs/mountpoints.before.log
  rg_log "$L" bash "$HERE/mount_points_test.sh" "$D/src" "$D/before" "$REGRESS_LE_BUILD" "$SYS" "$D/tree/$Q/config/udevil.conf"
  v=$(rg_fails "$L" 1 '^  FAIL ' '^  FAIL 1 ')
  rg_item mountpoints.before "$(rg_say "$v")" "$(rg_rest "$v")"
  patch -d "$D/src" -p1 -F0 -s -f --no-backup-if-mismatch < "$(echo "$D/tree/$Q/patches"/udevil-9002-*.patch)" &&
    patch -d "$D/src" -R -p1 -F0 -s -f --no-backup-if-mismatch < "$(echo "$D/tree/$Q/patches"/udevil-9003-*.patch)" ||
    { rg_item mountpoints.alias FAILED "cannot isolate the media alias change"; return 1; }
  L=$RG_W/logs/mountpoints.alias.log
  rg_log "$L" bash "$HERE/mount_points_test.sh" "$D/src" "$D/alias" "$REGRESS_LE_BUILD" "$SYS" "$D/tree/$Q/config/udevil.conf"
  v=$(rg_fails "$L" 1 '^  FAIL ' '^  FAIL 5 ')
  rg_item mountpoints.alias "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$D"
}

stage_systemd() {
  local T=$RG_W/systemd/tree L=$RG_W/logs/systemd.log v
  [ -n "${REGRESS_LE_BUILD:-}" ] || { rg_item systemd FAILED "no build folder (REGRESS_LE_BUILD)"; return 1; }
  rg_le_tree "$T" packages/sysutils/systemd/{package.mk,scripts/systemd-machine-id-setup} \
    packages/sysutils/systemd/config/sleep.conf.d/{README,sleep.conf.sample} \
    packages/mediacenter/kodi/system.d/kodi.target packages/mediacenter/LibreELEC-settings/system.d/factory-reset.{target,service} ||
    { rg_item systemd FAILED "cannot read the recipe and units"; return 1; }
  rg_log "$L" $RG_PY "$HERE/systemd_image_test.py" "$T" "$REGRESS_LE_BUILD" "$SYS"
  v=$(rg_pass "$L" '^SYSTEMD: [1-9][0-9]* binaries, [1-9][0-9]* entries, 28 controls passed$' '^  FAIL ')
  rg_item systemd "$(rg_say "$v")" "$(rg_rest "$v")"
  rg_rm "$RG_W/systemd"
  [ "$(rg_say "$v")" = PASSED ]
}

# What a person is left with when something fails (keeplog_test.sh), and with each of these made in a copy: seen
keeplog() {  # <item> installer|paste <scripts folder, from its package> <name|sed expression|file>...
  local item=$1 what=$2 from=$3 T=$RG_W/keeplog-$2 L=$RG_W/logs/keeplog-$2.log v m name expr f missed= n=0
  shift 3
  rg_le_tree "$T" "${from%/scripts}"
  rg_fresh "$RG_W/keeplog"
  rg_log "$L" bash "$HERE/keeplog_test.sh" "$what" "$T/$from" "$RG_W/keeplog/good" < /dev/null
  v=$(rg_pass "$L" "^keeplog $what: [0-9]+ checks, 0 failed\$")
  rg_item "$item" "$(rg_say "$v")" "$(rg_rest "$v")"
  for m; do
    name=${m%%|*} expr=${m#*|} f=${m##*|}; expr=${expr%|*}; n=$((n + 1))
    cp -a "$T/${from%/scripts}" "$RG_W/keeplog/$name"
    sed -i -e "$expr" "$RG_W/keeplog/$name/$f"
    cmp -s "$RG_W/keeplog/$name/$f" "$T/${from%/scripts}/$f" && { missed="$missed $name(not made)"; continue; }
    bash "$HERE/keeplog_test.sh" "$what" "$RG_W/keeplog/$name/scripts" "$RG_W/keeplog/$name.w" > "$RG_W/keeplog/$name.log" 2>&1 < /dev/null
    grep -a -q "^FAILED " "$RG_W/keeplog/$name.log" || missed="$missed $name"
  done
  if [ -z "$missed" ]; then rg_item "$item.mutants" PASSED "$n of $n caught"; else rg_item "$item.mutants" FAILED "not caught:$missed"; fi
  rg_rm "$T" "$RG_W/keeplog"
}

stage_installerlog() {
  keeplog installerlog installer packages/sysutils/hades-diag/scripts \
    'the-switch-asked|s/&& ON=1 .. { ON=; .*/\&\& ON=1 || exit 0/|scripts/installer.sh' \
    'the-switch-asked-by-the-service|s/^ConditionKernelCommandLine=installer$/&\nConditionPathExistsGlob=\/flash\/[Dd][Ii][Aa][Gg]-[Oo][Nn]*/|system.d/hades-diag-installer.service' \
    'any-start|/^grep -qw installer/d|scripts/installer.sh' \
    'as-long-as-with-the-switch|s/JMAX=\$OFF_JMAX/:/|scripts/installer.sh' \
    'often-all-along|s/|| EVERY=\$OFF_EVERY/|| :/|scripts/installer.sh' \
    'seldom-from-the-start|s/^OFF_LOOKS=30/OFF_LOOKS=3/|scripts/installer.sh' \
    'the-switch-changes-nothing|s/&& ON=1 ||/\&\& ON= ||/|scripts/installer.sh'
}

stage_paste() {
  keeplog paste paste packages/sysutils/busybox/scripts \
    'an-error-taken|s/ --fail / /|scripts/pastebinit' \
    'a-page-taken|/\[\[:space:\]\]/d|scripts/pastebinit' \
    'anything-taken|s/http:..?\*|https:..?\*)/*)/|scripts/pastebinit' \
    'it-says-nothing|s/^echo "Not uploaded.*//|scripts/pastebinit' \
    'it-does-not-fail|s/^exit 1/exit 0/|scripts/pastebinit'
}

stage_joystick() {
  local D=$RG_W/joystick Q=packages/mediacenter/kodi-binary-addons/peripheral.joystick L ver sha tb p v n
  [ -n "${REGRESS_LE_BUILD:-}" ] || { rg_item joystick FAILED "no build folder (REGRESS_LE_BUILD)"; return 1; }
  ver=$(rg_pkgvar $Q PKG_VERSION); sha=$(rg_pkgvar $Q PKG_SHA256)
  tb=$(rg_source peripheral.joystick "peripheral.joystick-$ver.tar.gz") && [ "$(sha256sum < "$tb" | cut -c1-64)" = "$sha" ] ||
    { rg_item joystick FAILED "no peripheral.joystick-$ver.tar.gz with PKG_SHA256 in REGRESS_SOURCES"; return 1; }
  rg_le_tree "$D/tree" $Q/patches || { rg_item joystick FAILED "no patches in the recipe"; return 1; }
  rg_fresh "$D/src"
  tar -xf "$tb" --strip-components=1 -C "$D/src" || { rg_item joystick FAILED "cannot unpack $tb"; return 1; }
  for p in "$D/tree/$Q/patches"/*.patch; do
    patch -d "$D/src" -p1 -F0 -s -f --no-backup-if-mismatch < "$p" ||
      { rg_item joystick FAILED "$(basename "$p") does not apply"; return 1; }
  done
  L=$RG_W/logs/joystick.log
  rg_log "$L" bash "$HERE/joystick_test.sh" "$D/src" "$D/out" "$REGRESS_LE_BUILD"
  v=$(rg_pass "$L" '^JOYSTICK: 15 checks, 0 failed$' '^FAIL: ')
  rg_item joystick "$(rg_say "$v")" "$(rg_rest "$v")"
  cp -a "$D/src" "$D/srcnew"
  sed -i 's/^  return m_deviceNumber == rhsUdev->m_deviceNumber/  return false \&\& m_deviceNumber == rhsUdev->m_deviceNumber/' "$D/srcnew/src/api/udev/JoystickUdev.cpp"
  L=$RG_W/logs/joystick.new.log
  rg_log "$L" bash "$HERE/joystick_test.sh" "$D/srcnew" "$D/new" "$REGRESS_LE_BUILD"
  v=$(rg_fails "$L" 1 '^FAIL: ' '^FAIL: a pad that stays ')
  rg_item joystick.new "$(rg_say "$v")" "$(rg_rest "$v")"
  for n in 9003 9002; do
    patch -d "$D/src" -R -p1 -F0 -s -f --no-backup-if-mismatch < "$(echo "$D/tree/$Q/patches"/peripheral.joystick-$n-*.patch)" ||
      { rg_item joystick.without-$n FAILED "peripheral.joystick-$n cannot be taken out"; return 1; }
    L=$RG_W/logs/joystick.without-$n.log
    rg_log "$L" bash "$HERE/joystick_test.sh" "$D/src" "$D/without-$n" "$REGRESS_LE_BUILD"
    if [ $n = 9003 ]; then v=$(rg_fails "$L" 2 '^FAIL: ' '^FAIL: (it works, in the place|two pads of a kind)')
    else v=$(rg_fails "$L" 6 '^FAIL: ' '^FAIL: (it works, in the place|two pads of a kind|Xbox 360 Wireless Receiver( \(XBOX\))?: (found|its first))'); fi
    rg_item joystick.without-$n "$(rg_say "$v")" "$(rg_rest "$v")"
  done
  rg_rm "$D"
}

rg_main "harness mkimage serial firewall autoshare sambaguest diagfilter diagstate savedstarts autorun nfsdiscovery avahi dhcp twointerfaces mountpoints installerlog paste joystick systemd" "$@"
