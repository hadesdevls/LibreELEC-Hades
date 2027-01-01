#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# keeplog_test.sh: what a person is left with when something fails:
#   installer  a start of the boot entry "Installer" keeps its journal on the drive it started from, with the switch of
#              the diagnostics on or off (packages/sysutils/hades-diag/scripts/installer.sh, with a journal, a boot
#              partition and a filter of the test, in a folder of its own)
#   paste      the command that uploads a log gives a link only when the server gave one (busybox/scripts/pastebinit, over
#              a server of the test on this PC)
# usage: keeplog_test.sh installer|paste <scripts folder> <empty work folder>
set -uo pipefail
WHAT=$1 S=$(cd "$2" && pwd) W=$3
mkdir -p "$W" && W=$(cd "$W" && pwd) || exit 2
[ -z "$(ls -A "$W")" ] || { echo "$W is not empty"; exit 2; }
CHECKS=0 FAILED=0
check() { CHECKS=$((CHECKS + 1)); if eval "$2"; then :; else FAILED=$((FAILED + 1)); echo "FAILED $1"; fi; }

if [ "$WHAT" = installer ]; then
  # (the service: the installer's entry alone starts it, whatever the switch says)
  U=$S/../system.d/hades-diag-installer.service
  check "the service asks for the entry Installer" "grep -q '^ConditionKernelCommandLine=installer$' $U"
  check "the service does not ask for the switch" "! grep -qi '^Condition.*\[Dd\]\|^Condition.*diag-on' $U"
  start() {  # <name> <kernel line> <switch file or -> <seconds> <journal lines>
    local R=$W/$1
    mkdir -p "$R"/{flash,run,proc,lib,bin,storage,tmp/installer}
    cp "$S"/{installer.sh,folder.sh,README.txt} "$R/lib/"
    printf '%s\n' "boot=UUID=1 $2" > "$R/proc/cmdline"
    echo "x $R/flash vfat ro,relatime 0 0" > "$R/proc/mounts"
    : > "$R/kmsg"
    [ "$3" = - ] || : > "$R/flash/$3"
    [ -n "${FOLDERS:-}" ] && for i in $FOLDERS; do mkdir -p "$R/flash/hades-diag/start-$i"; echo old > "$R/flash/hades-diag/start-$i/x"; done
    # the filter of the test: one name, so that what is kept is seen to have gone through it
    printf 'case "$1" in hostnote) echo filtered; exit;; esac\nsed "s/secret/[name]/g"\n' > "$R/lib/redact.sh"
    [ -n "${NOFILTER:-}" ] && rm "$R/lib/redact.sh"
    awk -v n="$5" 'BEGIN { for (i = 1; i <= n; i++) print "[ " i ".0] secret kernel: line " i " of the journal of this start" }' > "$R/journal"
    echo "the installer: secret, step 1" > "$R/tmp/installer/install.log"
    # a journal: from the cursor on, and the cursor of the last line
    cat > "$R/bin/journalctl" <<J
#!/bin/bash
from=1
for a; do case "\$a" in --after-cursor=*) from=\$((\${a#--after-cursor=} + 1));; esac; done
echo look >> $R/looks
n=\$(wc -l < $R/journal)
[ \$from -le \$n ] && { tail -n +\$from $R/journal; echo "-- cursor: \$n"; }
exit 0
J
    printf '#!/bin/bash\necho "$*" >> %s\ncase "$*" in *,rw*|*rw\\ *) sed -i "s/ ro,/ rw,/" %s;; *) sed -i "s/ rw,/ ro,/" %s;; esac\n' "$R/mounts" "$R/proc/mounts" "$R/proc/mounts" > "$R/bin/mount"
    printf '#!/bin/bash\necho "fs 1 1 %s 1%% x"\n' "${FREE:-900000}" > "$R/bin/df"
    # (its seconds are the test's: 100 looks do not take minutes)
    printf '#!/bin/bash\necho "$1" >> %s\nexec /usr/bin/sleep 0.02\n' "$R/sleeps" > "$R/bin/sleep"
    chmod +x "$R"/bin/*
    sed -e "s#^FLASH=.*#FLASH=$R/flash#; s#^RUN=.*#RUN=$R/run#; s#^PROC=.*#PROC=$R/proc#; s#^KMSG=.*#KMSG=$R/kmsg#; s#^L=.*#L=$R/lib#; s#^LOG=.*#LOG=$R/tmp/installer/install.log#" "$R/lib/installer.sh" > "$R/run.sh"
    sed -i -e "s#^FC=.*#FC=$R/storage/last-start#; s#^FM=.*#FM=$R/run/mark#" "$R/lib/folder.sh"
    PATH="$R/bin:$PATH" bash "$R/run.sh" > "$R/out" 2>&1 &
    P=$!
    /usr/bin/sleep "$4"
    # (a busy PC makes fewer looks in that time: up to a minute more for those that the case reads)
    for ((i = 0; i < 600; i++)); do
      [ "$(cat "$R/sleeps" 2> /dev/null | wc -l)" -lt "${LOOKS:-0}" ] && kill -0 $P 2> /dev/null || break
      /usr/bin/sleep 0.1
    done
    echo "[ 9999.0] secret kernel: the last line before the end" >> "$R/journal"
    kill -TERM $P 2>/dev/null
    wait $P 2>/dev/null
    K=$R/flash/hades-diag
  }
  LOOKS=33 start off "installer quiet" - 2 50
  check "off: the journal is kept" "[ \$(wc -l < $K/start-1/installer/journal.txt) = 51 ]"
  check "off: up to its last line" "grep -q 'the last line before the end' $K/start-1/installer/journal.txt"
  check "off: through the filter" "! grep -rq secret $K/start-1 && grep -q '\[name\]' $K/start-1/installer/journal.txt"
  check "off: the log of the installer" "grep -q 'step 1' $K/start-1/installer/install.txt"
  check "off: the note of the start" "grep -q '^kind: a start of the boot entry Installer' $K/start-1/start.txt && [ -f $K/README.txt ]"
  check "off: read-only again" "grep -q ' ro,' $W/off/proc/mounts && tail -1 $W/off/mounts | grep -q remount,ro"
  check "off: every 2 s for the first minute" "[ \$(sed -n 1,29p $W/off/sleeps | sort -u) = 2 ]"
  check "off: then every 15 s" "[ \$(sed -n '30,\$p' $W/off/sleeps | sort -u) = 15 ]"
  check "off: nothing new, nothing written" "[ \$(grep -c remount,rw $W/off/mounts) = 2 ]"
  start long "installer" DIAG-OFF.TXT 2 60000
  check "off, a long journal: 2 MiB of it, and it says so" "z=\$(wc -c < $K/start-1/installer/journal.txt); [ \$z -le 2097152 ] && [ \$z -gt 2090000 ] && grep -q 'cut here: the 2 MiB' $K/start-1/installer/journal.txt"
  start on "installer" DIAG-ON.TXT 2 60000
  check "on, the same journal: whole" "[ \$(wc -l < $K/start-1/installer/journal.txt) = 60001 ]"
  check "on: every 2 s all along" "[ \$(sort -u $W/on/sleeps) = 2 ]"
  FOLDERS="1 2 3 4 5 6 7 8 9" start older "installer" - 1 5
  check "off: the last seven starts stay, with this one" "[ \"\$(ls $K | grep start- | sort -t- -k2 -n | tr '\n' ' ')\" = 'start-3 start-4 start-5 start-6 start-7 start-8 start-9 start-10 ' ]"
  FREE=100000 start full "installer" - 1 5
  check "no room: nothing but the note" "[ ! -e $K/start-1 ] && [ ! -s $K/NO-ROOM.txt ]"
  start run "quiet" - 1 5
  check "another entry: nothing" "[ ! -e $K ] && [ ! -e $W/run/looks ]"
  NOFILTER=1 start nofilter "installer" - 1 5
  check "no filter: nothing" "[ ! -e $K ] && grep -q 'the filter of the diagnostics is missing' $W/nofilter/kmsg"
else
  cat > "$W/server.py" <<'Y'
import http.server
import sys
SAY = {'link': (200, 'https://paste.example/abc\n'), 'plain': (200, 'http://paste.example/abc'), 'no': (500, 'https://paste.example/abc\n'),
       'page': (200, '<html><a href="https://login.example/">log in</a>\n</html>\n'), 'empty': (200, ''), 'words': (200, 'https://x is busy'),
       'gone': (404, 'not here')}


class H(http.server.BaseHTTPRequestHandler):
    def do_POST(self):
        body = self.rfile.read(int(self.headers.get('Content-Length') or 0)) if self.headers.get('Content-Length') else b''
        open(sys.argv[2], 'wb').write(body)
        code, text = SAY[self.path.strip('/')]
        self.send_response(code)
        self.send_header('Content-Length', str(len(text)))
        self.end_headers()
        self.wfile.write(text.encode())

    def log_message(self, *a):
        pass


s = http.server.HTTPServer(('127.0.0.1', 0), H)
open(sys.argv[1], 'w').write(str(s.server_address[1]))
s.serve_forever()
Y
  python3 -I "$W/server.py" "$W/port" "$W/body" & SERVER=$!
  trap 'kill $SERVER 2>/dev/null' EXIT
  for i in $(seq 50); do [ -s "$W/port" ] && break; sleep 0.1; done
  echo "the log of the test" > "$W/log"
  paste() {  # <what the server says>
    sed "s#https://paste.libreelec.tv#http://127.0.0.1:$(cat "$W/port")/$1#; s#@DISTRONAME@-@OS_VERSION@#x#" "$S/pastebinit" > "$W/p"
    grep -q "127.0.0.1" "$W/p" || { echo "FAILED the address is not where it was"; exit 1; }
    out=$(env -u http_proxy sh "$W/p" "${@:2}" < "$W/log" 2> "$W/err"); rc=$?
  }
  for how in "$W/log" ""; do
    paste link $how
    check "a link (${how:+a file}${how:-stdin}): given" "[ $rc = 0 ] && [ '$out' = https://paste.example/abc ] && [ ! -s $W/err ]"
    check "a link: the log went" "grep -q 'the log of the test' $W/body"
  done
  paste plain; check "a link without a line end: given" "[ $rc = 0 ] && [ '$out' = http://paste.example/abc ]"
  for x in no page empty words gone; do
    paste $x; check "$x: no link, it fails and says so" "[ $rc = 1 ] && [ -z '$out' ] && grep -q '^Not uploaded: ' $W/err"
  done
  kill $SERVER; wait $SERVER 2>/dev/null
  paste link; check "no server: it fails and says so" "[ $rc = 1 ] && [ -z '$out' ] && grep -q '^Not uploaded: ' $W/err"
  check "a server that says nothing is not waited for" "grep -q -- '--connect-timeout 20 --speed-limit 1 --speed-time 60' $S/pastebinit"
fi
echo "keeplog $WHAT: $CHECKS checks, $FAILED failed"
[ $FAILED = 0 ]
