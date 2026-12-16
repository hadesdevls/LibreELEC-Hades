#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# run-logind.sh <dir>: logind_test (<dir>/t) on a bus of its own: a dbus-daemon that listens on a socket in <dir>/bus
# only (no service is started on demand, nothing of the system's buses), fake_logind.py (next to this script) on it,
# and the test with that bus as its system bus. Both stopped at the end by their own process ids. The socket is named
# from <dir>/bus, where the three run (its whole path may be longer than a socket's name can be). A bus or a fake
# that does not start is said with BROKEN (no check of the test is counted then).
D=$(cd "$1" && pwd) || exit 2
F=$(cd "$(dirname "$0")" && pwd)/fake_logind.py
bus=$D/bus
rm -rf "$bus" && mkdir -p "$bus" && cd "$bus" || exit 2
cat > bus.conf << 'EOF'
<!DOCTYPE busconfig PUBLIC "-//freedesktop//DTD D-Bus Bus Configuration 1.0//EN"
 "http://www.freedesktop.org/standards/dbus/1.0/busconfig.dtd">
<busconfig>
  <type>hades-test</type>
  <listen>unix:path=socket</listen>
  <auth>EXTERNAL</auth>
  <policy context="default">
    <allow user="*"/>
    <allow own="*"/>
    <allow send_type="method_call"/>
    <allow send_type="signal"/>
    <allow send_requested_reply="true" send_type="method_return"/>
    <allow send_requested_reply="true" send_type="error"/>
    <allow receive_type="method_call"/>
    <allow receive_type="method_return"/>
    <allow receive_type="error"/>
    <allow receive_type="signal"/>
  </policy>
</busconfig>
EOF
dbus-daemon --config-file="$bus/bus.conf" --nofork --nopidfile --nosyslog > daemon.log 2>&1 &
daemon=$!
fake=
stop() {
  [ -n "$fake" ] && kill "$fake" 2> /dev/null && wait "$fake" 2> /dev/null
  kill "$daemon" 2> /dev/null && wait "$daemon" 2> /dev/null
  return 0
}
for _ in $(seq 100); do [ -S socket ] && break; sleep 0.05; done
[ -S socket ] || { echo "BROKEN: no bus: $(head -c 300 daemon.log)"; stop; exit 2; }
address=unix:path=socket
python3 -I -B "$F" "$address" ready > fake.log 2>&1 &
fake=$!
for _ in $(seq 200); do [ -f ready ] && break; sleep 0.05; done
[ -f ready ] || { echo "BROKEN: the fake logind did not start: $(head -c 300 fake.log)"; stop; exit 2; }
DBUS_SYSTEM_BUS_ADDRESS=$address HADES_TEST_BUS=$address timeout 300 "$D/t"
e=$?
for _ in $(seq 40); do kill -0 "$fake" 2> /dev/null || break; sleep 0.05; done
stop
if [ -s fake.log ]; then echo "the fake logind said:"; sed 's/^/  /' fake.log; fi
exit $e
