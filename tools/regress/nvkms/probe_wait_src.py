#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""probe_wait_src.py <source of the kernel modules> [<mutant>]: that nvidia.ko waits for the probes of its own GPUs, not
of every driver of the system (nvidia-open-kernel-modules-9091; kernel-open/nvidia/nv-pci.c). The USB sound of a
motherboard that takes seconds to probe held the first picture of a start up otherwise.

- the driver is asynchronous, so that the kernel queues the probe of each of its devices before the registration returns;
- nv_pci_wait_for_probe_complete() waits for what is queued (async_synchronize_full()) first, and for the whole system
  (wait_for_device_probe()) only where none of its devices was probed then; nothing else of the module does;
- the registration asks it before it returns, and nvidia_init_module() counts the devices that were probed after that.
probe_wait_src.py mutants: the names of the mutants, one per line. Prints "probe wait: <n> rules, <m> failed", status 1
if one fails, 2 if the mutant cannot be made.
"""
import os
import re
import sys

ASYNC, SYSTEM = '    async_synchronize_full();\n', '    if (atomic_read(&num_probed_nv_devices) == 0)\n    {\n        wait_for_device_probe();\n    }\n'
MUTANTS = {'as-nvidia-has-it': (ASYNC + SYSTEM, '    wait_for_device_probe();\n'),
           'no-way-back': (SYSTEM, ''),
           'the-system-first': (ASYNC + SYSTEM, SYSTEM + ASYNC),
           'one-by-one': ('.driver.probe_type = PROBE_PREFER_ASYNCHRONOUS,', '.driver.probe_type = PROBE_FORCE_SYNCHRONOUS,')}


def main():
    if sys.argv[1:] == ['mutants']:
        print('\n'.join(MUTANTS))
        return 0
    top = os.path.join(sys.argv[1], 'kernel-open/nvidia')
    with open(os.path.join(top, 'nv-pci.c'), encoding='utf-8') as f:
        pci = f.read()
    with open(os.path.join(top, 'nv.c'), encoding='utf-8') as f:
        nv = f.read()
    if len(sys.argv) > 2:
        old, new = MUTANTS[sys.argv[2]]
        if pci.count(old) != 1:
            print('the mutant cannot be made')
            return 2
        pci = pci.replace(old, new)
        print('mutant ' + sys.argv[2] + ' made')
    code = re.sub(r'/\*.*?\*/', '', pci, flags=re.S)
    i = code.find('void nv_pci_wait_for_probe_complete(void)\n{')
    wait = code[i:code.find('\n}\n', i)] if i >= 0 else ''
    init = re.sub(r'/\*.*?\*/', '', nv, flags=re.S)
    i = code.find('\nint nv_pci_register_driver(void)\n{')
    register = code[i:code.find('\n}\n', i)] if i >= 0 else ''
    registered = re.search(r'pci_register_driver\(&nv_pci_driver\);.*nv_pci_wait_for_probe_complete\(\);.*return ', register, re.S)
    asked, counted = init.find('nv_drivers_init();'), init.find('atomic_read(&num_probed_nv_devices)')
    rules = (
        ('the kernel queues the probes of the driver', re.search(
            r'#if NV_PCI_ASYNC_PROBE_SUPPORTED\n\s*\.driver\.probe_type = PROBE_PREFER_ASYNCHRONOUS,', code)),
        ('what is queued is waited for first, the system only where no device was probed', re.search(
            r'\n    async_synchronize_full\(\);\n    if \(atomic_read\(&num_probed_nv_devices\) == 0\)\n    \{\n'
            r'        wait_for_device_probe\(\);\n    \}\n#endif$', wait)),
        ('the system is waited for nowhere else', code.count('wait_for_device_probe(') == 1 and
         'wait_for_device_probe(' not in init),
        ('the registration waits before it returns', registered),
        ('the devices are counted after it', 0 <= asked < counted))
    failed = [what for what, holds in rules if not holds]
    for what in failed:
        print('FAILED ' + what)
    print('probe wait: %d rules, %d failed' % (len(rules), len(failed)))
    return 1 if failed else 0


if __name__ == '__main__':
    sys.exit(main())
