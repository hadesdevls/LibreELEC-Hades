#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# mk-key-vectors.sh <xbmc/utils/QrCode.h of Kodi> <KeyVectors.cs>: the fixed data of the tests of the code for one phone, for the
# two installers (KeyTests.cs, phone_key_test.py):
#   Codes      what the encoder of Kodi gives for the texts of qr_texts (phone_key_test.py), compiled here from its header
#   Boot*      two small FAT16 partitions made with mkfs.fat and mcopy: one with nothing of a code, whose root folder has room for
#              one entry more in its first sector, and one with files called hades-key.txt and hades-key.txt.txt made by hand
#   Storage*   three small ext4 made with mke2fs: one with the name of the system (.cache/hostname), one that has not started yet
#              and has it in what was left ready, and one that keeps the version before its last update (.hades-before)
#   Steps      what the installer for Linux of this tree writes on those partitions, step by step (steps_said of
#              phone_key_test.py): the installer for Windows has to write the same
# The programs of FAT come from the toolchain of the build tree of REGRESS_LE_BUILD. Nothing in it is a secret: the codes are made up.
# Writes only the file that it is given and a folder of its own under /tmp, which it removes.
set -euo pipefail
QR=${1:?usage: mk-key-vectors.sh <QrCode.h> <KeyVectors.cs>} OUT=${2:?usage: mk-key-vectors.sh <QrCode.h> <KeyVectors.cs>}
HERE=$(cd "$(dirname "$0")" && pwd)
: "${REGRESS_LE_BUILD:?the build tree, for its toolchain}"
export PATH=$REGRESS_LE_BUILD/toolchain/bin:$REGRESS_LE_BUILD/toolchain/sbin:$PATH LC_ALL=C TZ=UTC
export E2FSPROGS_FAKE_TIME=1765843200 SOURCE_DATE_EPOCH=1765843200 # 2025-12-16 00:00:00 UTC
W=$(mktemp -d)
trap 'rm -rf "${W:?}"' EXIT

cat >"$W/codes.cpp" <<'CPP'
// each line of the input: a text in hexadecimal; for each, its modules, eight in a byte, row by row
#include "QrCode.h"
#include <iostream>
#include <string>
int main()
{
  std::string line;
  while (std::getline(std::cin, line))
  {
    std::string text;
    for (size_t i = 0; i + 1 < line.size(); i += 2)
      text += static_cast<char>(std::stoi(line.substr(i, 2), nullptr, 16));
    const auto code = KODI::UTILS::QR::Encode(text);
    if (!code.version)
      return 1;
    std::string out((code.dark.size() + 7) / 8, '\0');
    for (size_t i = 0; i < code.dark.size(); ++i)
      if (code.dark[i])
        out[i / 8] |= static_cast<char>(0x80 >> (i % 8));
    std::cout << out;
  }
}
CPP
g++ -std=c++20 -O1 -Wall -Wextra -I"$(dirname "$QR")" -o "$W/codes" "$W/codes.cpp"
python3 "$HERE/phone_key_test.py" --texts >"$W/texts"
"$W/codes" <"$W/texts" >"$W/codes.bin"

# <name> <file>...: 5 MiB, clusters of 512 bytes, with those files. SYSTEM is noise, and VERSION.TXT says which it is
boot() {
  local image=$W/$1 f
  shift
  truncate -s 5M "$image"
  mkfs.fat -F 16 -s 1 -r 64 -i 1a2b3c4d -n LIBREELEC "$image" >&2
  python3 -c 'import sys; x = 7; out = bytearray()
while len(out) < 5000: x = (x * 1664525 + 1013904223) & 0xFFFFFFFF; out.append(x >> 24)
sys.stdout.buffer.write(out)' >"$W/SYSTEM"
  printf 'LibreELEC Hades: which release SYSTEM is\n%s 30000 3.0\n' "$(head -c 4096 "$W/SYSTEM" | md5sum | cut -c1-32)" >"$W/VERSION.TXT"
  for f; do
    [ -e "$W/$f" ] || echo "what $f says" >"$W/$f"
    touch -d @1765843200 "$W/$f"
    mcopy -m -i "$image" "$W/$f" "::/$f"
  done
}
# (the label and 14 entries: one is left in the first sector, and the two of the file go to the second)
boot boot SYSTEM VERSION.TXT KERNEL LDLINUX.SYS A.TXT B.TXT C.TXT D.TXT E.TXT F.TXT G.TXT H.TXT I.TXT J.TXT
# (by hand: with an editor of Windows, longer than a cluster, and with its name twice ended)
{ printf '; %0600d\r\n' 0; printf 'key=AAAABBBBCCCCDDDDEEEE-_\r\n'; } >"$W/hades-key.txt"
printf '\357\273\277Key = 0123456789abcdefGHIJKL\r\n' >"$W/hades-key.txt.txt"
boot used SYSTEM hades-key.txt VERSION.TXT hades-key.txt.txt KERNEL
fsck.fat -n "$W/boot" >&2
fsck.fat -n "$W/used" >&2

mkdir -p "$W/a/.cache" "$W/b/.hades-setup"
echo 'salon-tv.casa' >"$W/a/.cache/hostname"
touch "$W/b/.please_resize_me"
printf 'language=es_es\nname=cine\n' >"$W/b/.hades-setup/answers"
mkdir -p "$W/c/.hades-before"
echo 'the kernel of before' >"$W/c/.hades-before/KERNEL"
echo 'the system of before' >"$W/c/.hades-before/SYSTEM"
find "$W/a" "$W/b" "$W/c" -exec touch -h -d @1765843200 {} +
storage() {
  truncate -s 1M "$W/$1.img"
  mke2fs -F -q -t ext4 -b 1024 -N 64 -O ^orphan_file,^has_journal -m 0 -U "$2" -E "hash_seed=$2,root_owner=0:0" -d "$W/$1" "$W/$1.img" >&2
  e2fsck -fn "$W/$1.img" >&2
}
storage a 5e1f0a3c-7d42-4b8e-9a61-2c3d4e5f6a7c
storage b 6f2a1b4d-8e53-4c9f-ab72-3d4e5f6a7b8d
storage c 7a3b2c5e-9f64-4d0a-bc83-4e5f6a7b8c9d

packed() { gzip -9n <"$1" | base64 -w0; }
{
  echo "// LibreELEC Hades installer for Windows: the fixed data of the self-test of the code for one phone (KeyTests.cs), which the test of the"
  echo "// installer for Linux reads too. Written by tools/regress/installer/mk-key-vectors.sh, which says what each one is. Nothing in it is a"
  echo "// secret: the codes are made up."
  echo "// SPDX-License-Identifier: GPL-2.0-or-later"
  echo ""
  echo "namespace Hades.Installer"
  echo "{"
  echo "    static class KeyVectors"
  echo "    {"
  echo "        public const string Codes = \"$(packed "$W/codes.bin")\";"
  echo "        public const string Boot = \"$(packed "$W/boot")\";"
  echo "        public const string BootUsed = \"$(packed "$W/used")\";"
  echo "        public const string Storage = \"$(packed "$W/a.img")\";"
  echo "        public const string StorageFirst = \"$(packed "$W/b.img")\";"
  echo "        public const string StorageBefore = \"$(packed "$W/c.img")\";"
  python3 "$HERE/phone_key_test.py" --steps "$W/boot" "$W/used"
  echo "    }"
  echo "}"
} >"$OUT"
echo "written $OUT ($(wc -c <"$OUT") bytes)" >&2
