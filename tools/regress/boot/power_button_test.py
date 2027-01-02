#!/usr/bin/python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""The power button of the computer, for the two programs that ask for a person at it: hades-ask (the initramfs) and
hades-confirm (the system, before the seal). What is that button and what is not is one table here, and both must say the
same of each device:
  - that of the ACPI firmware, and the one of a driver of the board (intel-hid and intel-vbtn, by which the firmware of
    many laptops tells of it, and gpio-keys, a pin of the board: soc_button_array) are it;
  - the power key of a keyboard, a remote or an infrared receiver is not, nor is a device that says the name, the host bus
    or the driver of that button and is not made by the platform bus: what is plugged in, and what a program makes.
hades-ask runs whole, on devices that are pipes and on a /sys/class/input of files; of hades-confirm, look(), with the
answers of the kernel given here. Then the places that have to agree: the drivers are built into the kernel (the init asks
before there are modules), and the rule of udev that leaves that button to logind names the same ones.
usage: power_button_test.py <tree of LibreELEC> <work folder> [<C compiler>]
Each mutation of either program must fail a check. The last line is ALL PASSED, or N FAILED."""

import importlib.util
import os
import re
import struct
import subprocess
import sys
import time
from importlib.machinery import SourceFileLoader

TREE, WORK = sys.argv[1:3]
CC = sys.argv[3] if len(sys.argv) > 3 else 'cc'
ASK = 'packages/sysutils/hades-verity/src/hades-ask.c'
CONFIRM = 'projects/Generic/filesystem/usr/lib/libreelec/hades-confirm'
RULE = 'packages/mediacenter/kodi/config/70-libinput-ignore-power-button.rules'
KERNEL = 'projects/Generic/linux/linux.x86_64.conf'
sys.dont_write_bytecode = True
POWER, VOLUME, ENTER, OK = 116, 114, 28, 352
ARROWS = [103, 105, 106, 108]
HOST, USB, BLUETOOTH, VIRTUAL = 0x19, 0x03, 0x05, 0x06
PLATFORM = '../../../bus/platform/drivers/'
# a device: (its name, bus, place, keys, the driver of what it hangs from as sysfs links it, or None), and whether it is it
DEVICES = {
    'acpi fixed': (('Power Button', HOST, 'LNXPWRBN/button/input0', [POWER], PLATFORM + 'acpi-button'), True),
    'acpi': (('Power Button', HOST, 'PNP0C0C/button/input0', [POWER, 143], PLATFORM + 'acpi-button'), True),
    'acpi, before the platform bus had it': (('Power Button', HOST, 'PNP0C0C/button/input0', [POWER], None), True),
    'intel-hid': (('Intel HID events', HOST, None, [POWER, VOLUME], PLATFORM + 'intel-hid'), True),
    'intel-hid, 5 buttons': (('Intel HID 5 button array', HOST, None, [POWER, VOLUME], PLATFORM + 'intel-hid'), True),
    'intel-vbtn': (('Intel Virtual Buttons', HOST, None, [POWER, VOLUME], PLATFORM + 'intel-vbtn'), True),
    'a pin of the board': (('gpio-keys', HOST, 'gpio-keys/input0', [POWER], PLATFORM + 'gpio-keys'), True),
    'the volume keys of a tablet': (('gpio-keys', HOST, 'gpio-keys/input0', [VOLUME], PLATFORM + 'gpio-keys'), False),
    'a USB keyboard': (('USB Keyboard', USB, 'usb-0000:00:14.0-3/input0', [POWER, ENTER] + ARROWS,
                        '../../../../../bus/hid/drivers/hid-generic'), False),
    'a USB device with the name of the button': (('Intel HID events', USB, 'LNXPWRBN/button/input0', [POWER],
                                                  '../../../../../bus/hid/drivers/hid-generic'), False),
    'a USB device that said the host bus': (('Intel HID events', HOST, '', [POWER],
                                             '../../../../../bus/usb/drivers/intel-hid'), False),
    'a Bluetooth remote': (('Remote', BLUETOOTH, 'aa:bb', [POWER, OK] + ARROWS, '../../../../bus/hid/drivers/hid-generic'), False),
    'an infrared receiver of the board': (('ITE8708 CIR transceiver', HOST, 'ite-cir/rx0', [POWER, OK] + ARROWS,
                                           '../../../../bus/pnp/drivers/ite-cir'), False),
    'another driver of the board': (('eeepc', HOST, '', [POWER], PLATFORM + 'some-wmi'), False),
    'made by a program': (('Intel HID events', HOST, None, [POWER], None), False),
    'made by a program, on its bus': (('Power Button', VIRTUAL, 'LNXPWRBN/button/input0', [POWER], None), False),
    'on the virtual bus, with that driver': (('Power Button', VIRTUAL, '', [POWER], PLATFORM + 'intel-hid'), False),
}


def words(keys):
    """capabilities/key: the keys in words of 64 bits, the highest first"""
    n = max(keys) // 64 + 1
    return ' '.join('%x' % sum(1 << k % 64 for k in keys if k // 64 == w) for w in reversed(range(n)))


def made(folder, device):
    """the device event0 in a folder: dev/event0, a pipe, and class/event0, what sysfs says of it"""
    name, bus, place, keys, driver = device
    subprocess.run(['rm', '-rf', folder], check=True)
    d = f'{folder}/class/event0/device'
    os.makedirs(d + '/capabilities')
    os.makedirs(d + '/id')
    os.makedirs(d + '/device')
    os.makedirs(folder + '/dev')
    os.makedirs(folder + '/proc/sys/kernel')
    os.mkfifo(folder + '/dev/event0')
    for path, text in (('name', name), ('capabilities/key', words(keys)), ('id/bustype', '%04x' % bus), ('phys', place or '')):
        with open(f'{d}/{path}', 'w') as f:
            f.write(text + '\n')
    if driver:
        os.symlink(driver, d + '/device/driver')


def ask(program, folder):
    """whether hades-ask takes the press of that power key as a yes"""
    open(folder + '/console', 'w').close()
    # (held open at both ends, as the device of the kernel: no end of file)
    fd = os.open(folder + '/dev/event0', os.O_RDWR | os.O_NONBLOCK)
    p = subprocess.Popen([program, '2', 'once', folder + '/console', folder + '/dev', folder + '/class', folder + '/proc'])
    try:
        # (once the question is on the console, the devices have been looked at)
        for _ in range(200):
            if 'press the power button' in open(folder + '/console').read():
                break
            time.sleep(0.01)
        press = struct.pack('llHHi', 0, 0, 1, POWER, 1) + struct.pack('llHHi', 0, 0, 0, 0, 0)
        while p.poll() is None:
            os.write(fd, press)
            try:
                return p.wait(0.5) == 0
            except subprocess.TimeoutExpired:
                # (nobody reads a device that cannot answer: that is the answer)
                p.kill()
                p.wait()
                return False
        return p.returncode == 0
    finally:
        os.close(fd)


def module(path, name):
    loader = SourceFileLoader(name, path)
    mod = importlib.util.module_from_spec(importlib.util.spec_from_loader(name, loader))
    loader.exec_module(mod)
    return mod


def confirm(mod, folder, device):
    """whether look() of hades-confirm says that the device is the power button: the kernel answers what the device says"""
    name, bus, place, keys, _ = device

    def ioctl(fd, request, buf, mutate=True):
        nr = request & 0xff
        if nr == 0x02:
            buf[:] = struct.pack('HHHH', bus, 1, 1, 1)
        elif nr == 0x07:
            if place is None:
                raise OSError('no place')
            buf[:len(place)] = place.encode()
        elif nr == 0x20:
            buf[0] = 1 << 1
        elif nr == 0x21:
            for k in keys:
                buf[k // 8] |= 1 << k % 8

    mod.fcntl = type('fcntl', (), {'ioctl': staticmethod(ioctl)})
    mod.driver_of.__defaults__ = (folder + '/class',)
    got = mod.look(folder + '/dev/event0')
    if got:
        os.close(got[0])
    return bool(got and got[1])


def checks(say, program=None, mod=None):
    for what, (device, is_it) in DEVICES.items():
        made(WORK + '/d', device)
        for name, got in (('hades-ask', program and ask(program, WORK + '/d')), ('hades-confirm', mod and confirm(mod, WORK + '/d', device))):
            if got is not None:
                say(got == is_it, f'{name}: {what}: {"the power button" if got else "not the power button"}')


failed = 0


def say(ok, what):
    global failed
    print(f'{"ok" if ok else "FAIL"}: {what}', flush=True)
    failed += 0 if ok else 1


def build(source, name):
    path = f'{WORK}/{name}'
    with open(path + '.c', 'w') as f:
        f.write(source)
    subprocess.run([CC, '-O1', '-Wall', '-Wno-unused-function', '-o', path, path + '.c'], check=True)
    return path


def python(source, name):
    with open(f'{WORK}/{name}.py', 'w', encoding='utf-8') as f:
        f.write(source)
    return module(f'{WORK}/{name}.py', name)


MUTANTS = {
    'B1': (ASK, 'the drivers of the board not looked at', ' || button_of_board(class, d->name));', ');'),
    'B2': (ASK, 'any driver of the platform bus', 'if (!strcmp(at + sizeof(platform) - 1, BUTTON_DRIVER[i]))', 'if (at)'),
    'B3': (ASK, 'that driver on any bus', 'platform[] = "/bus/platform/drivers/"', 'platform[] = "/drivers/"'),
    'B4': (ASK, 'the button on any bus', 'd->power = bus == BUS_HOST && bit', 'd->power = bit'),
    'B5': (ASK, 'intel-vbtn forgotten', '"intel-hid", "intel-vbtn", "gpio-keys"', '"intel-hid", "gpio-keys"'),
    'B6': (CONFIRM, 'the drivers of the board not looked at', ', driver_of(path))', ')'),
    'B7': (CONFIRM, 'any driver of the platform bus', 'driver in POWER_BUTTON_DRIVERS)', 'driver)'),
    'B8': (CONFIRM, 'that driver on any bus', "if bus.endswith('/bus/platform/drivers') else ''", 'if bus else \'\''),
    'B9': (CONFIRM, 'the button on any bus', 'power = bus == BUS_HOST and KEY_POWER', 'power = KEY_POWER'),
}

os.makedirs(WORK, exist_ok=True)
text = {p: open(os.path.join(TREE, p), encoding='utf-8').read() for p in (ASK, CONFIRM, RULE, KERNEL)}
checks(say, build(text[ASK], 'hades-ask'), python(text[CONFIRM], 'hades_confirm'))
theirs = re.findall(r'"([\w-]+)"', re.search(r'BUTTON_DRIVER\[\] = \{(.*?)\}', text[ASK]).group(1))
ours = re.findall(r"'([\w-]+)'", re.search(r'POWER_BUTTON_DRIVERS = \((.*?)\)', text[CONFIRM]).group(1))
rule = re.search(r'^SUBSYSTEMS=="platform", DRIVERS=="([^"]+)", ENV\{HADES_POWER_BUTTON\}="1"$', text[RULE], re.M)
say(theirs == ours == (rule.group(1).split('|') if rule else None), f'the three places name the same drivers: {theirs}')
for option in ('ACPI_BUTTON', 'INTEL_HID_EVENT', 'INTEL_VBTN', 'KEYBOARD_GPIO', 'INPUT_SOC_BUTTON_ARRAY'):
    say(f'\nCONFIG_{option}=y\n' in text[KERNEL], f'CONFIG_{option} is built into the kernel')
for n, (path, what, old, new) in MUTANTS.items():
    if text[path].count(old) != 1:
        say(False, f'mutation {n} ({what}): its text is {text[path].count(old)} times in the program')
        continue
    caught = []
    source = text[path].replace(old, new)
    hear = lambda ok, what: caught.append(what) if not ok else None
    if path == ASK:
        checks(hear, program=build(source, 'mutant-' + n))
    else:
        checks(hear, mod=python(source, 'mutant_' + n))
    say(bool(caught), f'mutation {n} caught, {what}: {caught[0] if caught else "by no check"}')
print('ALL PASSED' if not failed else f'{failed} FAILED')
sys.exit(1 if failed else 0)
