#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# acpi_load_qemu.py: linux-9840 (ACPICA: a method that a table calls while it loads fails, the load goes on) on a
# built kernel, in QEMU. Two SSDTs are written here byte by byte (AML, ACPI 6.5 chapter 20; nothing comes from
# elsewhere) and given to the VM with -acpitable, with an initramfs whose /hadestest lists the ACPI devices HADS*,
# their _UID and the lines of ACPI of the kernel log, then powers off:
#   LOADTEST  the body of Device (HTS2) calls MIDL(), which calls FAIL(), which divides by zero (as the DSDT of the
#             HONOR MagicBook Pro 14 of issue 35 calls GNUM() -> GINF() in the body of NFC0); HTS1 before it, the
#             _UID of HTS2 (7) after the call in the same device, HTS3 after the device
#   LOADTST2  the same call in the predicate of an If at the level of the table, and HTS4 after it
# Started as it is, the kernel must load LOADTEST past the error (HADS0001, HADS0002 with _UID 7, HADS0003, and the
# line "Hades: ignoring AE_AML_DIVIDE_BY_ZERO ...") and still drop LOADTST2 (no HADS0004: an If has nothing to branch
# on). And the other way: with acpi=strict it must drop LOADTEST too, as a kernel without linux-9840 does.
#
# Usage: acpi_load_qemu.py <bzImage> <work folder>
# One VM at a time (it refuses to start while any other qemu-system-x86_64 runs), with KVM; well under a minute.
# Writes only in <work folder>. Exit 0 when every check passes, 1 otherwise, 2 when it could not run.
import os
import shutil
import struct
import subprocess
import sys


def pkglen(content):
    n = len(content)
    if n + 1 <= 0x3F:
        return bytes([n + 1]) + content
    if n + 2 <= 0xFFF:
        t = n + 2
        return bytes([0x40 | (t & 0xF), (t >> 4) & 0xFF]) + content
    t = n + 3
    assert t <= 0xFFFFF
    return bytes([0x80 | (t & 0xF), (t >> 4) & 0xFF, (t >> 12) & 0xFF]) + content


def seg(s):
    assert len(s) == 4
    return s.encode('ascii')


ZERO, ONE, LOCAL0 = b'\x00', b'\x01', b'\x60'


def method(name, body):
    return b'\x14' + pkglen(seg(name) + b'\x00' + body)


def device(name, body):
    return b'\x5b\x82' + pkglen(seg(name) + body)


def name(n, data):
    return b'\x08' + seg(n) + data


def string(s):
    return b'\x0d' + s.encode('ascii') + b'\x00'


def byte(v):
    return b'\x0a' + bytes([v])


def store(src, dst):
    return b'\x70' + src + dst


def ret(v):
    return b'\xa4' + v


def divide(a, b):
    return b'\x78' + a + b + b'\x00' + b'\x00'


def if_(pred, body):
    return b'\xa0' + pkglen(pred + body)


def table(oem_table_id, aml):
    length = 36 + len(aml)
    t = bytearray(b'SSDT' + struct.pack('<I', length) + bytes([2, 0]) + b'HADES ' +
                  oem_table_id.encode('ascii') + struct.pack('<I', 1) + b'HADS' + struct.pack('<I', 1) + aml)
    t[9] = (-sum(t)) & 0xFF
    assert sum(t) & 0xFF == 0 and len(t) == length
    return bytes(t)


LOADTEST = table('LOADTEST',
                 method('FAIL', store(ZERO, LOCAL0) + ret(divide(ONE, LOCAL0))) +
                 method('MIDL', ret(b'FAIL')) +
                 device('HTS1', name('_HID', string('HADS0001'))) +
                 device('HTS2', name('_HID', string('HADS0002')) + name('VAL1', ZERO) + store(b'MIDL', b'VAL1') +
                        name('_UID', byte(7))) +
                 device('HTS3', name('_HID', string('HADS0003'))))
LOADTST2 = table('LOADTST2',
                 method('FAI2', store(ZERO, LOCAL0) + ret(divide(ONE, LOCAL0))) +
                 method('MID2', ret(b'FAI2')) +
                 name('VAL2', ZERO) +
                 if_(b'MID2', store(ONE, b'VAL2')) +
                 device('HTS4', name('_HID', string('HADS0004'))))

INIT = '''#!/usr/bin/busybox sh
B=/usr/bin/busybox
$B mkdir -p /proc /sys /dev
$B mount -t proc proc /proc
$B mount -t sysfs sysfs /sys
$B mount -t devtmpfs devtmpfs /dev 2>/dev/null
exec >/dev/console 2>&1
echo "HADES-LOADTEST begin $($B cat /proc/cmdline)"
for d in /sys/bus/acpi/devices/HADS*; do
  [ -e "$d" ] || continue
  echo "HADES-LOADTEST device ${d##*/} uid=$($B cat "$d/uid" 2>/dev/null)"
done
$B dmesg | $B grep -E "ACPI (Error|Warning)|while loading table|table load|tables successfully|Hades: ignoring" | $B sed -e 's/^/HADES-LOADTEST log /'
echo "HADES-LOADTEST end"
$B poweroff -f
'''


def cpio_newc(entries):
    out = bytearray()
    for ino, (path, mode, data) in enumerate(entries + [('TRAILER!!!', 0, b'')], 1):
        nm = path.encode() + b'\x00'
        out += ('070701' + ''.join('%08X' % v for v in (ino, mode, 0, 0, 1, 0, len(data), 0, 0, 0, 0, len(nm), 0))).encode()
        out += nm + b'\x00' * ((4 - (len(out) + len(nm)) % 4) % 4)
        out += data + b'\x00' * ((4 - (len(out) + len(data)) % 4) % 4)
    return bytes(out)


def boot(kernel, work, tag, extra):
    out = os.path.join(work, 'console-%s.txt' % tag)
    if os.path.exists(out):
        os.remove(out)
    cmd = ['qemu-system-x86_64', '-enable-kvm', '-cpu', 'host', '-machine', 'q35', '-m', '1024', '-smp', '2',
           '-kernel', kernel, '-initrd', os.path.join(work, 'hadestest.cpio'),
           '-append', ('rdinit=/hadestest console=hvc0 quiet ' + extra).strip(),
           '-acpitable', 'file=' + os.path.join(work, 'ssdt-loadtest.aml'),
           '-acpitable', 'file=' + os.path.join(work, 'ssdt-loadtst2.aml'),
           '-display', 'none', '-nodefaults', '-no-reboot',
           '-chardev', 'file,id=c0,path=' + out, '-device', 'virtio-serial-pci', '-device', 'virtconsole,chardev=c0']
    rc = subprocess.run(cmd, stdin=subprocess.DEVNULL, timeout=240).returncode
    with open(out, encoding='utf-8', errors='replace') as f:
        lines = [l.rstrip('\n') for l in f if 'HADES-LOADTEST' in l]
    lines = [l[l.index('HADES-LOADTEST') + len('HADES-LOADTEST '):] for l in lines]
    print('== %s (exit %d, %s)' % (tag, rc, extra or 'no argument'))
    for l in lines:
        print('   ' + l[:220])
    devices = {l.split()[1]: l.split('uid=')[1] for l in lines if l.startswith('device ')}
    log = [l for l in lines if l.startswith('log ')]
    return rc, devices, log, 'end' in lines


FAILS = 0


def check(what, ok):
    global FAILS
    print('  %s %s' % ('ok  ' if ok else 'FAIL', what))
    if not ok:
        FAILS += 1


def has(log, text):
    return any(text in l for l in log)


def main():
    if len(sys.argv) != 3 or not os.path.isfile(sys.argv[1]):
        print('usage: acpi_load_qemu.py <bzImage> <work folder>')
        return 2
    kernel, work = sys.argv[1], sys.argv[2]
    if not shutil.which('qemu-system-x86_64') or not os.access('/dev/kvm', os.W_OK):
        print('no qemu-system-x86_64 or no usable /dev/kvm')
        return 2
    if subprocess.run(['pgrep', '-f', '^qemu-system-x86_64'], stdout=subprocess.DEVNULL).returncode == 0:
        print('another qemu-system-x86_64 runs (one VM at a time): wait for it')
        return 2
    os.makedirs(work, exist_ok=True)
    with open(os.path.join(work, 'ssdt-loadtest.aml'), 'wb') as f:
        f.write(LOADTEST)
    with open(os.path.join(work, 'ssdt-loadtst2.aml'), 'wb') as f:
        f.write(LOADTST2)
    with open(os.path.join(work, 'hadestest.cpio'), 'wb') as f:
        f.write(cpio_newc([('hadestest', 0o100755, INIT.encode())]))
    print('kernel: %s' % kernel)

    rc, dev, log, end = boot(kernel, work, 'default', '')
    check('1a the VM ran to its end', rc == 0 and end)
    check('1b LOADTEST loaded past the error: HADS0001, HADS0002 with the _UID after the call (7), HADS0003',
          dev.get('HADS0001:00') is not None and dev.get('HADS0002:00') == '7' and dev.get('HADS0003:00') is not None)
    check('1c the kernel says so, once: "Hades: ignoring AE_AML_DIVIDE_BY_ZERO of a method called while the table loads"',
          sum('Hades: ignoring' in l for l in log) == 1 and
          has(log, 'Hades: ignoring AE_AML_DIVIDE_BY_ZERO of a method called while the table loads, continuing table load')
          and not has(log, '(SSDT:LOADTEST) while loading table'))
    check('1d LOADTST2 (the call in the predicate of an If) dropped as before: no HADS0004, the same error',
          'HADS0004:00' not in dev and has(log, 'AE_AML_DIVIDE_BY_ZERO, (SSDT:LOADTST2) while loading table'))

    rc, dev, log, end = boot(kernel, work, 'strict', 'acpi=strict')
    check('2a the VM ran to its end (acpi=strict)', rc == 0 and end)
    check('2b with acpi=strict LOADTEST is dropped as before: no HADS device, the load of LOADTEST failed, no line of Hades',
          not dev and has(log, 'AE_AML_DIVIDE_BY_ZERO, (SSDT:LOADTEST) while loading table')
          and not has(log, 'Hades: ignoring'))

    print('ACPILOAD %s: %d check(s) failed' % ('PASSED' if FAILS == 0 else 'FAILED', FAILS))
    return 0 if FAILS == 0 else 1


if __name__ == '__main__':
    sys.exit(main())
