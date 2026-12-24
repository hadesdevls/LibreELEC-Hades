#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Check the systemd build, package and system tree without running target code.

A point release can change SD_SHARED without changing the private library
names. Check the programs as a set, including the ones outside /usr/bin.
"""
import json
import os
import re
import stat
import struct
import sys
from pathlib import Path

SD = 'usr/lib/systemd/'
UNIT = SD + 'system/'
DEFAULT = UNIT + 'default.target'
RESET = UNIT + 'factory-reset.target'
MACHINE_ID = 'usr/bin/systemd-machine-id-setup'
SOCKET = UNIT + 'systemd-sysinstall.socket'
WANT = UNIT + 'sockets.target.wants/systemd-sysinstall.socket'
PACKAGE = 'packages/sysutils/systemd/'
# The recipe drops these commands and keeps only the debug generator.
REMOVED = {'usr/bin/' + name for name in (
    'kernel-install', 'systemd-creds', 'systemd-nspawn', 'timedatectl')}
REMOVED.update(SD + 'systemd-' + name for name in (
    'growfs', 'makefs', 'time-wait-sync', 'update-done'))


def check(ok, message):
    if not ok:
        raise ValueError(message)


def path(root, name):
    rel = Path(name)
    check(rel.parts and not rel.is_absolute() and '..' not in rel.parts, f'invalid path {name}')
    folder = root
    for part in rel.parts[:-1]:
        folder = folder / part
        check(stat.S_ISDIR(folder.lstat().st_mode), f'indirect parent of {name}')
    return root / rel


def regular(p):
    check(stat.S_ISREG(p.lstat().st_mode), f'expected regular file {p.name}')
    return p.read_bytes()


def entry(root, name):
    p = path(root, name)
    mode = p.lstat().st_mode
    if stat.S_ISLNK(mode):
        return 'link', os.readlink(p)
    return stat.S_IMODE(mode), regular(p)


def sections(data):
    # Stripping removes debug sections. Compare the allocated sections here
    # and every byte between the installed package and the system tree.
    check(data[:7] == b'\x7fELF\2\1\1' and data[18:20] == b'\x3e\0', 'expected x86-64 ELF')
    offset, = struct.unpack_from('<Q', data, 40)
    size, count, index = struct.unpack_from('<HHH', data, 58)
    check(size == 64 and index < count and offset + size * count <= len(data), 'bad section table')
    headers = [struct.unpack_from('<IIQQQQ', data, offset + size * i) for i in range(count)]
    start, length = headers[index][4:]
    names = data[start:start + length]
    result = {}
    for pos, kind, flags, addr, start, length in headers:
        if not flags & 2 or not length:  # SHF_ALLOC
            continue
        name = names[pos:names.index(b'\0', pos)]
        check(name and name not in result, 'bad section name')
        # SHT_NOBITS (.bss) has a size but no contents on disk.
        check(kind == 8 or start + length <= len(data), f'truncated {name!r}')
        value = b'' if kind == 8 else data[start:start + length]
        if name == b'.dynamic':
            # Only the tags up to DT_NULL are defined. Ignore unused slots.
            tags = list(struct.iter_unpack('<qQ', value))
            stop = next((i for i, (tag, _) in enumerate(tags) if tag == 0), None)
            check(stop is not None, 'missing DT_NULL')
            value = tags[:stop]
        result[name] = kind, flags, addr, length, value
    check(b'.text' in result and b'.dynsym' in result, 'missing code or symbols')
    return result


# Pin the decisions that would otherwise depend on optional host modules
# or target libraries. Keep EFI utilities separate from the boot loader.
OPTIONS = {'efi': True, 'tpm': False, 'bootloader': 'disabled', 'tpm2': 'disabled'}
FEATURES = {'ENABLE_EFI': 1, 'ENABLE_TPM': 0, 'HAVE_TPM2': 0, 'ENABLE_BOOTLOADER': 0,
            'ENABLE_UKIFY': 1}
BOOT_EFI = SD + 'boot/efi/'


def check_options(options, header):
    for key, value in OPTIONS.items():
        found = [opt['value'] for opt in options if opt['name'] == key and opt['section'] == 'user']
        check(len(found) == 1 and type(found[0]) is type(value) and found[0] == value,
              f'unexpected systemd option: {key}')
    for key, value in FEATURES.items():
        rows = re.findall(rf'^#(?:define|undef)[ \t]+{key}\b[^\n]*', header, re.M)
        check(rows == [f'#define {key} {value}'], f'unexpected systemd feature: {key}')


def check_boot_files(package):
    for name in ('usr/bin/bootctl', 'usr/bin/ukify', UNIT + 'tpm2.target'):
        mode = 0o644 if name.endswith('.target') else 0o755
        check(name in package and package[name][0] == mode and package[name][1],
              f'missing systemd file: {name}')
    check(package.get(SD + 'ukify') == ('link', '../../bin/ukify'), 'wrong ukify link')
    check(not any(name.startswith(BOOT_EFI) or re.search(r'\.efi(?:\.|$)', name, re.I)
                  for name in package), 'unexpected systemd EFI payload')


def targets(build, version):
    def info(key):
        return json.loads(regular(path(build, 'meson-info/' + key + '.json')))

    project = info('intro-projectinfo')
    check((project['descriptive_name'], project['version']) == ('systemd', version),
          'Meson project and recipe disagree')
    # A build folder can be moved after Meson recorded its absolute paths.
    origin = Path(info('meson-info')['directories']['build'])
    check(origin.is_absolute(), 'missing Meson build directory')
    files, removed = {}, set()
    for target in info('intro-targets'):
        if not target['installed'] or target['type'] not in ('executable', 'shared library', 'shared module'):
            continue
        source, = target['filename']
        dest = Path(target['install_filename'][0]).relative_to('/').as_posix()
        check(dest.startswith('usr/') and '..' not in Path(dest).parts, 'unexpected install path')
        check(dest not in files and dest not in removed, f'duplicate target {dest}')
        if dest in REMOVED or (dest.startswith(SD + 'system-generators/') and
                               dest != SD + 'system-generators/systemd-debug-generator'):
            removed.add(dest)
        else:
            files[dest] = path(build, Path(source).relative_to(origin))
    check(MACHINE_ID in files, 'missing machine ID tool')
    del files[MACHINE_ID]  # replaced by the LibreELEC script
    major = version.split('.')[0]
    required = {SD + 'systemd', SD + 'systemd-journald', SD + 'systemd-executor',
                SD + 'systemd-timesyncd', SD + 'system-generators/systemd-debug-generator',
                SD + f'libsystemd-shared-{major}.so', SD + f'libsystemd-core-{major}.so',
                'usr/bin/systemd-sysext', 'usr/bin/systemctl'}
    check(required <= files.keys() and all(any(k.startswith(lib) for k in files)
          for lib in ('usr/lib/libsystemd.so.0.', 'usr/lib/libudev.so.1.')), 'incomplete Meson targets')
    return files, removed


def installed(root):
    check(regular(path(root, '.libreelec-package')).splitlines() == [b'INFO_PKG_NAME="systemd"'],
          'wrong package stamp')
    files = {}

    def walk(folder):
        for p in sorted(folder.iterdir()):
            if stat.S_ISDIR(p.lstat().st_mode):
                walk(p)
                continue
            name = p.relative_to(root).as_posix()
            if (name == '.libreelec-package' or
                    (name.startswith('usr/include/') and name.endswith('.h')) or
                    (name.startswith(('usr/lib/pkgconfig/', 'usr/share/pkgconfig/')) and name.endswith('.pc'))):
                continue
            files[name] = entry(root, name)

    walk(root)
    return files


def installed_sections(data, name):
    # Match only Meson's edit. Check the complete dynamic string table,
    # including symbol and library names. Paths have the same reserved slots.
    expected = sections(data)
    strings = bytearray(expected[b'.dynstr'][-1])
    tags = expected[b'.dynamic'][-1]
    paths = [(i, off) for i, (tag, off) in enumerate(tags) if tag in (15, 29)]
    if not paths:
        return expected
    (index, offset), = paths
    end = strings.index(0, offset)
    if name.startswith(SD + 'libsystemd-core-'):
        # The two private libraries live in the same directory after install.
        strings[offset:end] = b'X' * (end - offset)
        tags.pop(index)
    else:
        target = b'/usr/lib/systemd\0'
        check(offset + len(target) <= end + 1, f'short runpath: {name}')
        strings[offset:offset + len(target)] = target
    expected[b'.dynstr'] = (*expected[b'.dynstr'][:-1], bytes(strings))
    return expected


def check_build(files, package):
    binaries = {name for name, (mode, data) in package.items() if mode != 'link' and data.startswith(b'\x7fELF')}
    check(binaries == files.keys(), f'ELF inventory differs: {sorted(binaries ^ files.keys())}')
    for name in sorted(files):
        check(installed_sections(regular(files[name]), name) == sections(package[name][1]), f'build mismatch: {name}')


SLEEP_LINK = 'etc/systemd/sleep.conf.d'
SLEEP_DATA = 'usr/config/sleep.conf.d/'


def check_suspend(tree, package):
    check(package.get(SLEEP_LINK) == ('link', '/storage/.config/sleep.conf.d'),
          'wrong sleep configuration directory')
    folder = PACKAGE + 'config/sleep.conf.d/'
    samples = {name: regular(path(tree, folder + name)) for name in ('README', 'sleep.conf.sample')}
    for name, source in samples.items():
        check(package.get(SLEEP_DATA + name) == (0o644, source), f'wrong sleep file: {name}')
    check(not any(n.startswith(SLEEP_DATA) and n.endswith('.conf') for n in package),
          'unexpected suspend override')
    example = [s.strip() for s in samples['sleep.conf.sample'].splitlines()
               if s.strip() and not s.lstrip().startswith(b'#')]
    check(example == [b'[Sleep]', b'SuspendState=freeze'], 'invalid sleep example')


def image_files(tree, package):
    check_suspend(tree, package)
    check(package.get('usr/sbin/init') == ('link', '../lib/systemd/systemd'), 'wrong init')
    check(package.get(DEFAULT) == ('link', 'graphical.target'), 'unexpected package default')
    check(RESET in package and SOCKET in package and WANT not in package, 'unexpected unit set')
    script = regular(path(tree, PACKAGE + 'scripts/systemd-machine-id-setup'))
    check(package.get(MACHINE_ID) == (0o755, script), 'wrong machine ID script')
    expected = dict(package)
    expected[DEFAULT] = 'link', 'kodi.target'
    for unit in ('kodi.target', 'factory-reset.target', 'factory-reset.service'):
        owner = 'kodi' if unit == 'kodi.target' else 'LibreELEC-settings'
        source = f'packages/mediacenter/{owner}/system.d/{unit}'
        expected[UNIT + unit] = 0o644, regular(path(tree, source))
    return expected


def compare(expected, actual):
    for name, item in expected.items():
        check(actual.get(name) == item, f'image mismatch: {name}')
    check(not actual.keys() - expected.keys(), f'unexpected files: {sorted(actual.keys() - expected.keys())}')


def read_image(system, expected, removed):
    names = expected.keys() | removed | {WANT}
    # A file installed by a different package would also become a local override.
    sleep = path(system, SLEEP_DATA + 'README').parent
    names.update(SLEEP_DATA + f.name for f in sleep.glob('*.conf'))
    # Look only in systemd's own directory. Hades ships EFI files from other packages.
    try:
        efi = path(system, BOOT_EFI + 'entry').parent
    except FileNotFoundError:
        pass
    else:
        names.update(BOOT_EFI + p.name for p in efi.iterdir())
    for kind in ('core', 'shared'):
        names.update(SD + p.name for p in path(system, SD + 'systemd').parent.glob(f'libsystemd-{kind}-*.so'))
    result = {}
    for name in sorted(names):
        try:
            result[name] = entry(system, name)
        except FileNotFoundError:
            pass  # compare reports missing files by name
    return result


def controls(tree, expected, actual, files, package, options, header):
    passed = 0

    # Change only the in-memory views. A failure elsewhere never counts.
    def rejects(reason, test, *args):
        nonlocal passed
        try:
            test(*args)
        except ValueError as exc:
            check(str(exc) == reason, f'wrong failure: {exc}')
            passed += 1
            return
        raise ValueError(f'missed {reason}')

    daemon = SD + 'systemd-journald'
    library, = (name for name in files if name.startswith(SD + 'libsystemd-shared-'))
    for name in (daemon, library):
        wrong = {name: package[SD + 'systemd']}
        rejects(f'image mismatch: {name}', compare, expected, actual | wrong)
        # Even if the system tree and package agree, require the right build.
        rejects(f'build mismatch: {name}', check_build, {name: files[name]}, wrong)
    binary = package[daemon][1]
    changed = binary.replace(b'/usr/lib/systemd\0', b'/bad/lib/systemd\0', 1)
    check(changed != binary, 'no private library path to change')
    rejects(f'build mismatch: {daemon}', check_build, {daemon: files[daemon]}, {daemon: (0o755, changed)})
    rejects(f'image mismatch: {SOCKET}', compare, expected, actual | {SOCKET: None})
    rejects(f'image mismatch: {DEFAULT}', compare, expected, actual | {DEFAULT: package[DEFAULT]})
    rejects(f'image mismatch: {RESET}', compare, expected, actual | {RESET: package[RESET]})
    rejects(f'unexpected files: {[WANT]}', compare, expected, actual | {WANT: ('link', '../systemd-sysinstall.socket')})
    rejects('wrong sleep configuration directory', check_suspend, tree,
            package | {SLEEP_LINK: ('link', '/run/sleep.conf.d')})
    for name in ('README', 'sleep.conf.sample'):
        rejects(f'wrong sleep file: {name}', check_suspend, tree,
                package | {SLEEP_DATA + name: (0o644, b'')})
    rejects('unexpected suspend override', check_suspend, tree,
            package | {SLEEP_DATA + 'sleep.conf': package[SLEEP_DATA + 'sleep.conf.sample']})
    for key, value in OPTIONS.items():
        wrong = [item if item['name'] != key else
                 {**item, 'value': 'auto' if isinstance(value, str) else not value} for item in options]
        rejects(f'unexpected systemd option: {key}', check_options, wrong, header)
    for key, value in FEATURES.items():
        wrong = header.replace(f'#define {key} {value}', f'#define {key} {1 - value}')
        rejects(f'unexpected systemd feature: {key}', check_options, options, wrong)
    for name in ('usr/bin/bootctl', 'usr/bin/ukify', UNIT + 'tpm2.target'):
        rejects(f'missing systemd file: {name}', check_boot_files,
                {k: v for k, v in package.items() if k != name})
    rejects('wrong ukify link', check_boot_files, package | {SD + 'ukify': ('link', 'ukify')})
    # These files may come from custom targets, outside the ELF inventory.
    for name in (BOOT_EFI + 'linuxx64.efi.stub', 'usr/share/other/BOOTX64.EFI'):
        rejects('unexpected systemd EFI payload', check_boot_files, package | {name: (0o644, b'MZ')})
    return passed


def main(tree, build, system):
    recipe = regular(path(tree, PACKAGE + 'package.mk')).decode()
    version, = re.findall(r'^PKG_VERSION="([0-9]+(?:\.[0-9]+)+)"$', recipe, re.M)
    meson = path(build, f'build/systemd-{version}/.x86_64-libreelec-linux-gnu')
    root = path(build, f'install_pkg/systemd-{version}')
    for folder in (meson, root):
        check(stat.S_ISDIR(folder.lstat().st_mode), f'expected directory {folder.name}')
    options = json.loads(regular(path(meson, 'meson-info/intro-buildoptions.json')))
    header = regular(path(meson, 'config.h')).decode()
    check_options(options, header)
    files, removed = targets(meson, version)
    package = installed(root)
    check_boot_files(package)
    check_build(files, package)
    expected = image_files(tree, package)
    actual = read_image(system, expected, removed)
    compare(expected, actual)
    count = controls(tree, expected, actual, files, package, options, header)
    print(f'SYSTEMD: {len(files)} binaries, {len(expected)} entries, {count} controls passed')


if __name__ == '__main__':
    try:
        main(*(Path(arg).resolve(strict=True) for arg in sys.argv[1:]))
    except (OSError, ValueError, KeyError, IndexError, TypeError, struct.error) as exc:
        sys.exit(f'  FAIL {exc}')
