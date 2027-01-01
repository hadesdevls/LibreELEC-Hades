#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# A PC with a cable (eth0) and Wi-Fi (wlan0) in one network, with a NAS in it: what goes to the NAS takes the cable
# whatever came first, and what comes from it does too, since only the interface of an address says that it has it (run
# by two_interfaces_test.sh, in a network of its own).
# usage: two_interfaces_test.py <program that sets an address> <network.conf>       ends with an error when a check fails
import json
import re
import socket
import subprocess
import sys

CABLE, WIFI, NAS = '10.9.0.20', '10.9.0.33', '10.9.0.77'
ORDER = 'ethernet,wifi,cellular'
checks = failed = 0


def check(what, value, expected):
    global checks, failed
    checks += 1
    failed += value != expected
    print('ok' if value == expected else 'FAIL', f'{checks}: {what}:', value, *([] if value == expected else ['not', expected]))


def ip(line):
    return subprocess.run(['ip', '-j', *line.split()], check=True, capture_output=True, text=True).stdout


def connects(program, interface, order=ORDER, address=None):
    subprocess.run([program, interface, 'ethernet' if interface == 'eth0' else 'wifi',
                    address or (CABLE if interface == 'eth0' else WIFI), '24', order], check=True)


def leaves(*interfaces):
    for name in interfaces:
        ip(f'addr flush dev {name}')


def way():
    route = json.loads(ip(f'route get {NAS}'))[0]
    return route['dev'], route['prefsrc']


def who_has(address):
    """The interfaces that say to the NAS that they have that address, which is asked in all of the network"""
    told = []
    for name in ('eth0', 'wlan0'):
        with socket.socket(socket.AF_PACKET, socket.SOCK_RAW, socket.htons(0x0806)) as s:
            s.bind(('far_' + name, 0x0806))
            s.settimeout(.4)
            mac = s.getsockname()[4]
            s.send(b'\xff' * 6 + mac + b'\x08\x06' + b'\x00\x01\x08\x00\x06\x04\x00\x01' + mac + socket.inet_aton(NAS) +
                   bytes(6) + socket.inet_aton(address))
            try:
                while True:
                    reply = s.recv(64)
                    if reply[20:22] == b'\x00\x02' and reply[28:32] == socket.inet_aton(address):
                        told.append(name)
                        break
            except TimeoutError:
                pass
    return told


def main(program, conf):
    ip('link set lo up')
    for name in ('eth0', 'wlan0'):
        ip(f'link add {name} type veth peer name far_{name}')
        ip(f'link set {name} up')
        ip(f'link set far_{name} up')
    for key, value in re.findall(r'^net\.ipv4\.conf\.all\.(arp_\w+) *= *(\d+)$', open(conf).read(), re.M):
        with open(f'/proc/sys/net/ipv4/conf/all/{key}', 'w') as f:
            f.write(value)

    connects(program, 'wlan0')
    check('Wi-Fi alone', way(), ('wlan0', WIFI))
    connects(program, 'eth0')
    check('and then the cable', way(), ('eth0', CABLE))
    check('who has the address of the cable', who_has(CABLE), ['eth0'])
    check('who has the address of Wi-Fi', who_has(WIFI), ['wlan0'])
    connects(program, 'wlan0')
    connects(program, 'eth0')
    check('the leases renewed', (way(), len(json.loads(ip('route show 10.9.0.0/24')))), (('eth0', CABLE), 2))
    leaves('eth0')
    check('the cable gone', way(), ('wlan0', WIFI))
    connects(program, 'eth0')
    check('and back', way(), ('eth0', CABLE))
    leaves('eth0', 'wlan0')
    connects(program, 'eth0')
    connects(program, 'wlan0')
    check('the cable first', way(), ('eth0', CABLE))
    leaves('eth0', 'wlan0')
    connects(program, 'eth0', 'wifi,ethernet')
    connects(program, 'wlan0', 'wifi,ethernet')
    check('Wi-Fi preferred by the user', way(), ('wlan0', WIFI))
    leaves('eth0', 'wlan0')
    connects(program, 'wlan0', '-')
    connects(program, 'eth0', '-')
    check('no preference: as always', [r.get('metric', 0) for r in json.loads(ip('route show 10.9.0.0/24'))], [0, 0])
    leaves('eth0', 'wlan0')
    connects(program, 'eth0', address='10.8.0.20')
    connects(program, 'wlan0')
    check('two networks', way(), ('wlan0', WIFI))
    print(f'{"FAILED" if failed else "PASSED"}: {failed} failed of {checks} checks')
    return failed != 0


if __name__ == '__main__':
    sys.exit(main(*sys.argv[1:]))
