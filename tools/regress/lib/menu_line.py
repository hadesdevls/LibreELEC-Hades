#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""menu_line.py <raw disk image> add|set <words> : the kernel line of a virtual machine, as its own menus have it.

The tests that start an image with QEMU's -kernel choose the kernel line themselves, and since 2.0 the seal stops a
start whose line is in none of the boot menus of the image, unless a person allows it at the computer. This makes the
line one of them: in the image given (a copy, never the one that was built), the entry that the GRUB menus start by
themselves gets the words after its own line (add) or in its place (set). It prints the line to start with.

mtools: of the host, of the toolchain in $HADES_TOOLCHAIN, or of a build folder of this tree. Exit 1, and why, when the
image has no such entry."""
import glob
import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile

MENUS = ('::/EFI/BOOT/grub.cfg', '::/grub.cfg')


def boot_offset(image):
    """Where the first partition starts, in bytes, by the GPT (sectors of 512 bytes, as the images are made)."""
    with open(image, 'rb') as disk:
        disk.seek(512)
        header = disk.read(92)
        if header[:8] != b'EFI PART':
            sys.exit('menu_line.py: %s has no GPT' % image)
        disk.seek(struct.unpack_from('<Q', header, 72)[0] * 512)
        return struct.unpack_from('<Q', disk.read(128), 32)[0] * 512


def mtool(name):
    root = os.path.abspath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '../../..'))
    places = [os.path.join(os.environ.get('HADES_TOOLCHAIN', '/nonexistent'), 'bin', name),
              *glob.glob(os.path.join(glob.escape(root), 'build.*/toolchain/bin', name))]
    found = shutil.which(name) or next((p for p in places if os.access(p, os.X_OK)), None)
    if not found:
        sys.exit('menu_line.py: no %s: neither of the host nor of a toolchain (HADES_TOOLCHAIN=<folder> names one)' % name)
    return found


def change(text, how, words):
    """The menu with the new line, and the line, with one space between its words. None: no default entry."""
    def plain(name):  # as the init reads the names: without quotes and spaces
        return re.sub(r'["\'\s]', '', name)

    lines = text.split('\n')
    default = entry = None
    for line in lines:
        found = re.match(r'\s*(?:set\s+)?default=(.*)', line)
        if found:
            default = plain(found.group(1))
    for number, line in enumerate(lines):
        found = re.match(r'\s*menuentry\s+["\']([^"\']*)["\']', line)
        if found:
            entry = plain(found.group(1))
        found = re.match(r'(\s*linux\s+\S+\s+)(.*?)\s*$', line)
        if found and entry is not None and entry == default:
            new = words if how == 'set' else found.group(2) + ' ' + words
            lines[number] = found.group(1) + new + ('\r' if line.endswith('\r') else '')
            return '\n'.join(lines), ' '.join(new.split())
    return None


def main():
    if len(sys.argv) != 4 or sys.argv[2] not in ('add', 'set'):
        sys.exit(__doc__)
    image, how, words = sys.argv[1:]
    drive = '%s@@%d' % (image, boot_offset(image))
    environment = dict(os.environ, MTOOLS_SKIP_CHECK='1', LC_ALL='C')
    result = None
    for menu in MENUS:
        read = subprocess.run([mtool('mtype'), '-i', drive, menu], capture_output=True, env=environment)
        if read.returncode:
            continue
        changed = change(read.stdout.decode('utf-8'), how, words)
        if not changed:
            sys.exit('menu_line.py: %s has no entry that starts by itself' % menu)
        with tempfile.NamedTemporaryFile(suffix='.cfg') as file:
            file.write(changed[0].encode('utf-8'))
            file.flush()
            subprocess.run([mtool('mcopy'), '-o', '-i', drive, file.name, menu], check=True, env=environment)
        result = result or changed[1]
    if not result:
        sys.exit('menu_line.py: no GRUB menu in the boot partition of %s' % image)
    print(result)


if __name__ == '__main__':
    main()
