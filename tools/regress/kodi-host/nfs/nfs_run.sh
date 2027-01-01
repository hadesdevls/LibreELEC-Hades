#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# nfs_run.sh <folder of nfs_build.sh> <python...>: the test and its server, in a network of their own
set -e
H=$(cd "$(dirname "$0")" && pwd) D=$(cd "$1" && pwd)
shift
E=$D/export
mkdir -p "$E/links/real/Season 1" "$E/scan/1" "$E/scan/2"
head -c 9000001 /dev/urandom > "$E/film.bin"
for f in scan/1/v1.mkv scan/1/v2.mkv scan/2/v1.mkv scan/2/v2.mkv; do head -c 200000 /dev/urandom > "$E/$f"; done
mkdir -p "$E/many"
for i in $(seq 800); do : > "$E/many/a film with a long name, as they have $i.mkv"; done
echo film > "$E/links/real/film.mkv"
ln -sfn real "$E/links/rel"
ln -sfn real/film.mkv "$E/links/relfile.mkv"
ln -sfn /export/links/real "$E/links/abs"
ln -sfn nothere "$E/links/dangling"
# Use the same short address in the client and server. An absolute path to
# a named test case can exceed the limit on UNIX socket addresses.
export NFSD_CONTROL=./ctl NFSD_FOLDER=$E D H
exec unshare --user --map-root-user --net bash -c '
cd "$D" || exit 3
ip link set lo up || exit 3
"$@" "$H/nfsd3.py" "$NFSD_CONTROL" "/export=$NFSD_FOLDER" > "$D/server.log" 2>&1 &
server=$!
for i in $(seq 200); do grep -q "^READY" "$D/server.log" && break; sleep 0.05; done
timeout 170 "$D/t"
status=$?
kill $server; wait $server 2> /dev/null
grep -v "^READY" "$D/server.log" | sed "s/^/server: /" | head
exit $status' nfs "$@"
