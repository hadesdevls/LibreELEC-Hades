#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# mk-drive-vectors.sh <DriveVectors.cs>: the fixed data of the self-test of the installer for Windows for the secret of
# the drive (DriveSecret.cs). Two small ext4 file systems that hold what scripts/mkimage puts into the storage of an
# image: the key slot (.hades-secureboot/key, 4096 bytes) and the empty file of the drive's secrets
# (.hades-secureboot/drive, 69632 bytes: a map with its 16 places free, then the 16 places, line ends), made with the
# same lines. One with blocks of 4 KiB, one with blocks of 1 KiB, as the storage of an image has them (a place is 4
# blocks there). Made with mke2fs -d with fixed identifiers and a fixed time for the file system, and checked by
# e2fsck; the times of the inodes are those of the files of the run (mke2fs -d copies them), so two runs do not give
# the same bytes, and the self-test holds to what each file system says, not to its hash. Where debugfs says that the
# file is goes into the vectors, so that the reader of the installer is compared with debugfs. Nothing in it is a
# secret.
# Writes only the file that it is given and a folder of its own under /tmp, which it removes.
set -euo pipefail
OUT=${1:?usage: mk-drive-vectors.sh <DriveVectors.cs>}
W=$(mktemp -d)
trap 'rm -rf "$W"' EXIT
export E2FSPROGS_FAKE_TIME=1765843200 # 2025-12-16 00:00:00 UTC
export LC_ALL=C TZ=UTC
mkdir -p "$W/fs"
touch "$W/fs/.please_resize_me"
# (the lines of scripts/mkimage)
mkdir -m 0700 "$W/fs/.hades-secureboot"
{ printf 'hades-secureboot-slot 1\n'; head -c 4072 /dev/zero | tr '\0' '\n'; } >"$W/fs/.hades-secureboot/key"
chmod 0600 "$W/fs/.hades-secureboot/key"
{ printf 'HadesMap\001'; head -c 71 /dev/zero; head -c 69552 /dev/zero | tr '\0' '\n'; } >"$W/fs/.hades-secureboot/drive"
chmod 0600 "$W/fs/.hades-secureboot/drive"
[ "$(stat -c %s "$W/fs/.hades-secureboot/drive")" = 69632 ]
find "$W/fs" -exec touch -h -d @1765843200 {} +

# <name> <block size> <size in KiB> <UUID>: the C# of one file system
one() {
  local name=$1 bs=$2 kib=$3 uuid=$4 img=$W/$1.img blocks first
  rm -f "$img"
  truncate -s "${kib}K" "$img"
  mke2fs -F -q -t ext4 -b "$bs" -O ^orphan_file -m 0 -U "$uuid" -E "hash_seed=$uuid,root_owner=0:0" -d "$W/fs" "$img" >&2
  e2fsck -fn "$img" >&2
  # the blocks of the file, in its order, as debugfs gives them
  blocks=$(debugfs -R "blocks .hades-secureboot/drive" "$img" 2>/dev/null)
  first=$(echo "$blocks" | awk '{ print $1 }')
  # (blocks in a row from the first one: the whole file in one run)
  echo "$blocks" | awk -v n=$((69632 / bs)) '{ if (NF != n) exit 1; for (i = 2; i <= NF; i++) if ($i != $1 + i - 1) exit 1 }' ||
    { echo "$name: the file of the drive's secrets is not in one run of $((69632 / bs)) blocks: $blocks" >&2; exit 1; }
  echo "        // $name: blocks of $bs bytes, $kib KiB; the file of the drive's secrets in one run of $((69632 / bs)) blocks from block $first (debugfs)"
  echo "        public const string ${name} = \"$(gzip -9n <"$img" | base64 -w0)\";"
  echo "        public const long ${name}DriveAt = $((first * bs));"
}

{
  echo "// LibreELEC Hades installer for Windows: the fixed data of the self-test of the secret of the drive (DriveSecret.cs). Written by"
  echo "// tools/regress/installer/mk-drive-vectors.sh with mke2fs $(mke2fs -V 2>&1 | head -n 1 | awk '{ print $2 }'); nothing in it is a secret: two small ext4 file systems"
  echo "// (gzip, base64) with the key slot and the empty file of the drive's secrets that scripts/mkimage puts into the storage of an image."
  echo "// SPDX-License-Identifier: GPL-2.0-or-later"
  echo ""
  echo "namespace Hades.Installer"
  echo "{"
  echo "    static class DriveVectors"
  echo "    {"
  one Ext4Drive4k 4096 8192 5e1f0a3c-7d42-4b8e-9a61-2c3d4e5f6a7b
  one Ext4Drive1k 1024 4096 6f2a1b4d-8e53-4c9f-ab72-3d4e5f6a7b8c
  echo "    }"
  echo "}"
} >"$OUT"
echo "written $OUT ($(wc -c <"$OUT") bytes)" >&2
