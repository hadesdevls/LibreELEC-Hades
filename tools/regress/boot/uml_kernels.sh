#!/bin/bash
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026-present Hades
#
# uml_kernels.sh <archive of Linux> <toolchain folder> <folder>
#
# (3.0) Two kernels of the version of the recipe for User-Mode Linux: a program of this computer that is a whole kernel,
# without a virtual machine or any right of root (system_start_test.py runs the init in them). Each is built as those of an image are,
# with a module key of its own made in its build, so that <folder>/linux-a and <folder>/linux-b are the kernels of two
# builds, and <folder>/a.pem, a.x509, b.pem and b.x509 their keys (of these two alone: they sign nothing else).
# <folder>/sign-file is the one of their sources. Without modules nor network: what the start of a system needs (the
# loop devices, dm-verity with the signature of its root, dm-crypt and dm-snapshot, squashfs, FAT, ext4, the keys of the
# kernel, evdev and uinput).
set -euo pipefail
export LC_ALL=C TZ=UTC
TAR=$(realpath "$1") T=$(realpath "$2") OUT=$(realpath -m "$3")
rm -rf -- "$OUT"
mkdir -p "$OUT/src"
tar -xf "$TAR" --strip-components=1 -C "$OUT/src"
cd "$OUT/src"
# (its disks answer a flush without making it: the loop over the parts of a request does nothing for one that has none.
# What a power cut leaves can only be told where a flush is one: crypt_cut_test.py)
F=arch/um/drivers/ubd_kern.c
sed -i 's/^\t\t\tfor (i = 0; !req->error && i < req->desc_cnt; i++)$/\t\t\tif (req_op(req->req) == REQ_OP_FLUSH)\n\t\t\t\tdo_io(req, NULL);\n&/' $F
[ "$(grep -c 'do_io(req, NULL);' $F)" = 1 ] || { echo "the flush of $F is not where it was"; exit 1; }
# (flex, and the headers of OpenSSL for sign-file)
export PATH=$PATH:$T/bin
mk() { make ARCH=um HOSTCFLAGS="-I$T/include" HOSTLDFLAGS="-L$T/lib -Wl,-rpath,$T/lib" -j"${JOBS:-6}" "$@"; }
mk defconfig > "$OUT/build.log" 2>&1
cat >> .config <<'C'
CONFIG_BLK_DEV_INITRD=y
CONFIG_MODULES=y
CONFIG_MODULE_SIG=y
CONFIG_MODULE_SIG_ALL=y
CONFIG_MODULE_SIG_SHA512=y
CONFIG_MODULE_SIG_KEY="certs/signing_key.pem"
CONFIG_SYSTEM_TRUSTED_KEYS=""
CONFIG_MD=y
CONFIG_BLK_DEV_DM=y
CONFIG_DM_CRYPT=y
CONFIG_DM_SNAPSHOT=y
CONFIG_CRYPTO_XTS=y
CONFIG_CRYPTO_AES=y
CONFIG_DM_VERITY=y
CONFIG_DM_VERITY_VERIFY_ROOTHASH_SIG=y
CONFIG_BLK_DEV_LOOP=y
CONFIG_SQUASHFS=y
CONFIG_SQUASHFS_ZSTD=y
CONFIG_VFAT_FS=y
CONFIG_NLS_CODEPAGE_437=y
CONFIG_NLS_ISO8859_1=y
CONFIG_NLS_UTF8=y
CONFIG_EXT4_FS=y
CONFIG_DEVTMPFS=y
CONFIG_TMPFS=y
CONFIG_SECURITY=y
CONFIG_SECURITYFS=y
CONFIG_KEYS=y
CONFIG_ASYMMETRIC_KEY_TYPE=y
CONFIG_ASYMMETRIC_PUBLIC_KEY_SUBTYPE=y
CONFIG_X509_CERTIFICATE_PARSER=y
CONFIG_PKCS8_PRIVATE_KEY_PARSER=y
CONFIG_PKCS7_MESSAGE_PARSER=y
CONFIG_SYSTEM_TRUSTED_KEYRING=y
CONFIG_SYSTEM_DATA_VERIFICATION=y
CONFIG_CRYPTO_RSA=y
CONFIG_CRYPTO_SHA256=y
CONFIG_CRYPTO_SHA512=y
CONFIG_INPUT_EVDEV=y
CONFIG_INPUT_MISC=y
CONFIG_INPUT_UINPUT=y
# CONFIG_DEBUG_INFO is not set
# CONFIG_SOUND is not set
# CONFIG_NET is not set
C
mk olddefconfig >> "$OUT/build.log" 2>&1
for o in DM_CRYPT DM_SNAPSHOT CRYPTO_XTS CRYPTO_SHA256 BLK_DEV_INITRD DM_VERITY_VERIFY_ROOTHASH_SIG PKCS8_PRIVATE_KEY_PARSER INPUT_UINPUT SECURITYFS SQUASHFS_ZSTD; do
  grep -q "^CONFIG_$o=y$" .config || { echo "no CONFIG_$o"; exit 1; }
done
for k in a b; do
  rm -f certs/signing_key.*
  mk linux scripts >> "$OUT/build.log" 2>&1 || { tail -n 20 "$OUT/build.log"; exit 1; }
  cp linux "$OUT/linux-$k"
  cp certs/signing_key.pem "$OUT/$k.pem"
  cp certs/signing_key.x509 "$OUT/$k.x509"
done
cp scripts/sign-file "$OUT/sign-file"
grep '^CONFIG_MODULE_SIG_HASH=' .config | cut -d'"' -f2 > "$OUT/sig-hash"
cd "$OUT"
rm -rf src
! cmp -s a.x509 b.x509 && "./linux-a" --version > version
echo "UML kernels: $(cat version)"
