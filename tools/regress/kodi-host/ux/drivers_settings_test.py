# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# drivers_settings_test.py <the add-on: its folder with resources/>: the setting "Drivers that do not start" of the
# LibreELEC settings add-on (System > Drivers, LibreELEC-settings-9251; issue #14, a sound card whose driver stops the
# start): its strings in English and the three Spanish languages, its place in defaults.py (a file of
# /storage/.config/modprobe.d, which is /etc/modprobe.d and which every update keeps), its group in System, and with a
# made-up computer (sysfs, udev's data, the modules of the kernel, the files of modprobe.d, the kernel's command line):
#  - what is offered: the loadable drivers of devices that the start and these menus do not need, each with the names
#    of its devices, also a driver of a device that has none bound (found by its modalias, as kmod finds it); never the
#    drivers of display, storage, USB controllers, keyboards and remotes, a driver that also drives one of those, one
#    built into the kernel, or one that the system itself keeps off;
#  - what the list writes (blacklist lines, whole, 0644; no file for none; other files of the folder untouched), what
#    it says of a driver kept off by another file or by the boot menu, a driver of the file whose device is gone, and
#    every answer: a cancel, nothing changed, a file that cannot be written, a restart or not.
# modules/system.py of the add-on is imported with stand-ins for Kodi (xbmc, xbmcgui, oe, log, hostname, timezone,
# os_tools). Prints ok:/FAIL: lines and ALL PASSED or <n> FAILED last.
import inspect
import os
import re
import shutil
import stat
import sys
import tempfile
import types

sys.dont_write_bytecode = True  # (nothing written into the source under test)
ADDON = sys.argv[1]
LIB = os.path.join(ADDON, 'resources', 'lib')
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- the strings (30200 to 30209)
IDS = list(range(30200, 30210))


def po_entries(path):
    text = open(path, encoding='utf-8').read()
    out = {}
    for m in re.finditer(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', text, re.M):
        out.setdefault(int(m.group(1)), []).append((m.group(2), m.group(3)))
    return out


english = {}
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    p = os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po')
    entries = po_entries(p) if os.path.exists(p) else {}
    ok = all(len(entries.get(n, [])) == 1 for n in IDS)
    check(ok, f'{lang}: the strings 30200 to 30209, once each')
    if not ok:
        continue
    if lang == 'en_gb':
        english = {n: entries[n][0][0] for n in IDS}
        check(all(entries[n][0][1] == '' for n in IDS), 'en_gb: English in msgid, msgstr empty')
        continue
    check(all(entries[n][0][0] == english.get(n) for n in IDS), f'{lang}: the msgids are the English ones')
    check(all(entries[n][0][1] and entries[n][0][1] != entries[n][0][0] for n in IDS), f'{lang}: every one translated')
    check(all(re.findall(r'%[sd]', entries[n][0][1]) == re.findall(r'%[sd]', entries[n][0][0]) for n in IDS),
          f'{lang}: the same placeholders as the English')
    # the entry by the name that the boot menu shows it with in that language (34781)
    entry = '\\"%s\\"' % entries.get(34781, [('', '')])[0][1]
    check(len(entry) > 4, f'{lang}: the boot menu has a name for the entry that starts LibreELEC Hades')
    check(all(w in entries[30202][0][1] for w in ('modprobe.blacklist=', ' e,', 'F10', 'Tab', entry, 'linux',
                                                  '/storage/.config/modprobe.d/hades-drivers-off.conf')),
          f'{lang}: the help names the boot parameter, the keys of both boot menus, the entry and the file')
help_en = english.get(30202, '')
check(help_en.startswith('For experts.') and 'after every update' in help_en and 'untick it' in help_en and
      'for that one start' in help_en and 'press e,' in help_en and 'press F10' in help_en and 'press Tab' in help_en,
      'en_gb: the help says for whom, that updates keep it, the way back, and the way in for one start in both menus')
check(english.get(30205) == 'kept off by the boot menu, for this start only',
      'en_gb: the boot menu keeps a driver off for that start only')


# ---- stand-ins for Kodi
class Dialog:
    script = []
    shown = []

    def _answer(self, what):
        if not Dialog.script:
            raise AssertionError(f'no answer scripted for {what}')
        return Dialog.script.pop(0)

    def select(self, h, items, preselect=-1, **kw):
        raise AssertionError('no select is shown')

    def multiselect(self, h, items, preselect=None, **kw):
        Dialog.shown.append(('multiselect', h, list(items), list(preselect or [])))
        return self._answer('multiselect')

    def ok(self, h, t):
        Dialog.shown.append(('ok', h, t))

    def yesno(self, h, t, **kw):
        Dialog.shown.append(('yesno', h, t, kw.get('defaultbutton')))
        return self._answer('yesno')

    def textviewer(self, h, t):
        Dialog.shown.append(('textviewer', h, t))


LOG = []
RUN = []
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object)
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DialogProgress=object, DialogProgressBG=object,
                                DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, ListItem=object)
oe = types.SimpleNamespace(_=lambda n: f's{n}' + (' %s' if n in (30204, 30207) else ''), notify=lambda *a, **k: None,
                           read_setting=lambda *a: None, write_setting=lambda *a: None, xbmcm=None, winOeMain=None)
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('oe', oe),
                  ('hostname', types.SimpleNamespace()), ('timezone', types.SimpleNamespace()),
                  ('os_tools', types.SimpleNamespace(execute=lambda c, *a, **k: RUN.append(c)))):
    sys.modules[name] = mod
sys.path.insert(0, LIB)
sys.path.insert(0, os.path.join(LIB, 'modules'))
import defaults  # noqa: E402
import system  # noqa: E402

work = tempfile.mkdtemp(prefix='drivers-settings-')
try:
    d = getattr(defaults, 'system', {})
    check(d.get('DRIVERS_OFF') == '/storage/.config/modprobe.d/hades-drivers-off.conf',
          'defaults: DRIVERS_OFF in /storage/.config/modprobe.d (/etc/modprobe.d), which updates keep')
    s = system.system(None)
    g = s.struct.get('drivers', {})
    st = g.get('settings', {}).get('drivers_off', {})
    check(g.get('name') == 30200 and st.get('action') == 'set_drivers_off' and st.get('type') == 'button' and
          st.get('InfoText') == 30202 and st.get('name') == 30201, 'System > Drivers > Drivers that do not start: a button')
    orders = [v.get('order') for v in s.struct.values()]
    check(len(orders) == len(set(orders)), 'the order of the group is its own')
    check('self.load_drivers_off()' in inspect.getsource(system.system.load_menu), 'shown each time the list is (load_menu)')

    # ---- a made-up computer
    sysfs = os.path.join(work, 'sys')
    drivers = os.path.join(work, 'drivers')
    udev = os.path.join(work, 'udev')
    mods = os.path.join(work, 'modules')
    user = os.path.join(work, 'modprobe.d')
    sysmp = os.path.join(work, 'sysmodprobe')
    for x in (udev, mods, user, sysmp):
        os.makedirs(x)

    def write(path, text):
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'w') as f:
            f.write(text)

    def bind(dev, drv, module):
        dd = os.path.join(drivers, drv)
        os.makedirs(dd, exist_ok=True)
        if module != 'builtin' and not os.path.lexists(os.path.join(dd, 'module')):
            os.symlink(f'../../../module/{module}', os.path.join(dd, 'module'))
        os.symlink(dd, os.path.join(dev, 'driver'))

    def pci(slot, cls, ven, dev, drv=None, module=None, modalias='', names=None):
        p = os.path.join(sysfs, 'bus', 'pci', 'devices', slot)
        write(os.path.join(p, 'class'), f'0x{cls:06x}\n')
        write(os.path.join(p, 'vendor'), f'0x{ven}\n')
        write(os.path.join(p, 'device'), f'0x{dev}\n')
        write(os.path.join(p, 'modalias'), modalias + '\n')
        if drv:
            bind(p, drv, module or drv)
        if names:
            write(os.path.join(udev, f'+pci:{slot}'),
                  f'I:1\nE:ID_VENDOR_FROM_DATABASE={names[0]}\nE:ID_MODEL_FROM_DATABASE={names[1]}\nG:x\n')

    def usb(dev, man, prod, interfaces):
        p = os.path.join(sysfs, 'bus', 'usb', 'devices', dev)
        write(os.path.join(p, 'manufacturer'), man + '\n')
        write(os.path.join(p, 'product'), prod + '\n')
        write(os.path.join(p, 'idVendor'), '1235\n')
        write(os.path.join(p, 'idProduct'), '8210\n')
        for n, (cls, drv) in enumerate(interfaces):
            i = os.path.join(sysfs, 'bus', 'usb', 'devices', f'{dev}:1.{n}')
            write(os.path.join(i, 'bInterfaceClass'), f'{cls:02x}\n')
            write(os.path.join(i, 'modalias'), f'usb:v1235p8210d0100dc00dsc00dp00ic{cls:02X}isc01ip00in0{n}\n')
            if drv:
                bind(i, drv, drv)

    XONAR = 'pci:v000013F6d00008788sv00001043sd000085F4bc04sc01i00'
    pci('0000:01:00.0', 0x030000, '10de', '2702', 'nvidia', names=('NVIDIA Corporation', 'AD103 [GeForce RTX 4080 SUPER]'))
    pci('0000:01:00.1', 0x040300, '10de', '22bb', 'snd_hda_intel', names=('NVIDIA Corporation', 'AD103 High Definition Audio Controller'))
    pci('0000:02:00.0', 0x010802, '144d', 'a80c', 'nvme', names=('Samsung Electronics Co Ltd', 'NVMe SSD Controller'))
    pci('0000:03:00.0', 0x0c0330, '1022', '15b6', 'xhci_hcd', 'xhci_pci')
    pci('0000:04:00.0', 0x020000, '10ec', '8125', 'r8169')
    pci('0000:05:00.0', 0x040100, '13f6', '8788', modalias=XONAR,
        names=('C-Media Electronics Inc', 'CMI8788 [Oxygen HD Audio] (Xonar Essence STX II)'))
    pci('0000:06:00.0', 0x040300, '1022', '15e3', 'snd_hda_intel', names=('Advanced Micro Devices, Inc. [AMD]', 'Family 17h/19h HD Audio Controller'))
    pci('0000:07:00.0', 0x028000, '14c3', '7961', modalias='pci:v000014C3d00007961sv00001A3Bsd00005300bc02sc80i00')
    pci('0000:00:14.0', 0x0c0500, '1022', '790b', 'piix4_smbus', 'i2c_piix4')
    pci('0000:08:00.0', 0x0c0330, '1b21', '3241', 'shared_mod')
    pci('0000:09:00.0', 0x048000, '1b21', '0612', 'shared_mod')
    pci('0000:0a:00.0', 0x040100, '1234', '5678', modalias='pci:v00001234d00005678sv00000000sd00000000bc04sc01i00')
    # a sound card driven by a driver built into the kernel (no module), which a loadable module matches too
    pci('0000:0b:00.0', 0x040300, '8086', 'a0c8', 'builtin_snd', 'builtin',
        modalias='pci:v00008086d0000A0C8sv00001043sd00001E52bc04sc03i80')
    usb('1-2', 'flirc.tv', 'flirc', [(0x03, 'usbhid')])
    usb('1-3', 'Focusrite', 'Scarlett 2i2 USB', [(0x01, 'snd_usb_audio'), (0x01, 'snd_usb_audio'), (0xfe, None)])
    os.makedirs(os.path.join(sysfs, 'bus', 'usb', 'devices', 'usb1'))
    write(os.path.join(mods, 'modules.dep'), ''.join(
        f'kernel/x/{m}.ko.zst: kernel/y/dep.ko.zst\n' for m in
        ('nvidia', 'snd-hda-intel', 'nvme', 'xhci-pci', 'r8169', 'snd-virtuoso', 'snd-oxygen', 'mt7921e', 'usbhid',
         'snd-usb-audio', 'shared_mod', 'old_mod', 'snd-sof-pci')))
    write(os.path.join(mods, 'modules.alias'),
          '# Aliases extracted from modules themselves.\n'
          'alias pci:v000013F6d00008789sv*sd*bc*sc*i* snd_oxygen\n'
          'alias pci:v000013F6d00008788sv00001043sd000085F4bc*sc*i* snd_virtuoso\n'
          'alias pci:v000013F6d00008788sv00001043sd000085F4bc*sc*i* snd_virtuoso\n'
          'alias pci:v000014C3d00007961sv*sd*bc*sc*i* mt7921e\n'
          'alias pci:v00008086d0000A0C8sv*sd*bc*sc*i* snd_sof_pci\n'
          'alias usb:v*p*d*dc*dsc*dp*ic01isc01ip*in* snd_usb_audio\n')
    write(os.path.join(user, 'xonar.conf'), '# by hand\nblacklist snd-virtuoso\n')
    write(os.path.join(sysmp, 'wifi.conf'), 'blacklist mt7921e\n')
    cmdline = os.path.join(work, 'cmdline')
    write(cmdline, 'BOOT_IMAGE=/KERNEL boot=UUID=1 quiet modprobe.blacklist=snd_virtuoso,other\n')
    own = os.path.join(user, 'hades-drivers-off.conf')
    s.DRIVERS_OFF, s.SYS_ROOT, s.UDEV_DATA, s.MODULES_DIR = own, sysfs, udev, mods
    s.KERNEL_CMDLINE, s.SYSTEM_MODPROBE = cmdline, (sysmp,)

    # ---- what is offered
    offered, kept = system.drivers_offered(system.driver_devices(sysfs, udev), mods, system.modprobe_kept_off([sysmp]))
    check(list(offered) == ['r8169', 'snd_hda_intel', 'snd_usb_audio', 'snd_virtuoso'],
          f'offered: the drivers of a network card, of sound cards bound or not, of USB sound ({list(offered)})')
    check(offered.get('snd_hda_intel') == ['NVIDIA Corporation AD103 High Definition Audio Controller',
                                           'Advanced Micro Devices, Inc. [AMD] Family 17h/19h HD Audio Controller'],
          'a driver with the names of all its devices, from udev\'s database')
    check(offered.get('snd_virtuoso') == ['C-Media Electronics Inc CMI8788 [Oxygen HD Audio] (Xonar Essence STX II)'],
          'a device kept off has no driver bound: its driver found by its modalias, once, without a module of another device')
    check(offered.get('r8169') == ['PCI 10ec:8125'] and offered.get('snd_usb_audio') == ['Focusrite Scarlett 2i2 USB'],
          'a device without a name in udev\'s database: its IDs; a USB device: its maker and product, once')
    check({'nvidia', 'nvme', 'xhci_pci', 'usbhid', 'shared_mod'} <= kept and not ({'nvidia', 'nvme', 'xhci_pci', 'usbhid',
          'shared_mod', 'i2c_piix4', 'mt7921e', 'snd_sof_pci', 'builtin_snd'} & set(offered)),
          'never: display, storage, USB controller, a remote, a driver that also drives one of those, a module not in '
          'modules.dep, one that the system keeps off, a driver built into the kernel or a module that matches its '
          'device')

    # ---- the list
    s.load_drivers_off()
    check('hidden' not in g and st['name'] == 's30201', 'shown, with no driver kept off')
    Dialog.shown.clear(); LOG.clear(); RUN.clear()
    Dialog.script = [[3], False]
    s.set_drivers_off()
    ms = [x for x in Dialog.shown if x[0] == 'multiselect']
    check(len(ms) == 1 and ms[0][1] == 's30201' and ms[0][3] == [] and ms[0][2] == [
        'r8169: PCI 10ec:8125',
        'snd_hda_intel: NVIDIA Corporation AD103 High Definition Audio Controller, Advanced Micro Devices, Inc. [AMD] '
        'Family 17h/19h HD Audio Controller',
        'snd_usb_audio: Focusrite Scarlett 2i2 USB',
        'snd_virtuoso: C-Media Electronics Inc CMI8788 [Oxygen HD Audio] (Xonar Essence STX II) (s30204 xonar.conf; s30205)'],
        'the list: each driver with its devices, what else keeps it off, nothing ticked')
    check(open(own).read() == system.DRIVERS_OFF_HEADER + 'blacklist snd_virtuoso\n' and
          stat.S_IMODE(os.stat(own).st_mode) == 0o644, 'ticked: a blacklist line in the file, 0644')
    check(sorted(os.listdir(user)) == ['hades-drivers-off.conf', 'xonar.conf'] and
          open(os.path.join(user, 'xonar.conf')).read() == '# by hand\nblacklist snd-virtuoso\n',
          'nothing else in the folder, the file written by hand untouched')
    yn = [x for x in Dialog.shown if x[0] == 'yesno']
    check(len(yn) == 1 and yn[0][2] == 's30207 snd_virtuoso' and yn[0][3] == 10 and RUN == [],
          'asked whether to restart now (no by default); no: nothing run')
    check(any('from the next start these drivers do not start: snd_virtuoso (before: none)' in m for l, m in LOG),
          'the change in the log of Kodi')
    check(st['name'] == 's30201 (snd_virtuoso)', 'the list says what is kept off now')

    Dialog.shown.clear(); RUN.clear()
    Dialog.script = [[], True]
    s.set_drivers_off()
    ms = [x for x in Dialog.shown if x[0] == 'multiselect']
    check(ms and ms[0][3] == [3], 'what the file keeps off is ticked')
    check(not os.path.exists(own) and os.path.exists(os.path.join(user, 'xonar.conf')),
          'nothing ticked: no file of the setting')
    yn = [x for x in Dialog.shown if x[0] == 'yesno']
    check(len(yn) == 1 and yn[0][2] == 's30208' and RUN == ['/usr/bin/systemctl --no-block reboot'],
          'yes: the system restarts')
    check(st['name'] == 's30201', 'the list says that none is kept off')

    for answer, what in ((None, 'the list closed'), ([], 'nothing changed')):
        Dialog.shown.clear(); RUN.clear()
        Dialog.script = [answer]
        s.set_drivers_off()
        check(not os.path.exists(own) and not [x for x in Dialog.shown if x[0] == 'yesno'] and RUN == [],
              f'{what}: nothing written, nothing asked')

    # a driver of the file whose device is gone: listed, ticked, and can be unticked
    write(own, system.DRIVERS_OFF_HEADER + 'blacklist old_mod\nblacklist snd_virtuoso\n')
    Dialog.shown.clear()
    Dialog.script = [[4], False]
    s.set_drivers_off()
    ms = [x for x in Dialog.shown if x[0] == 'multiselect']
    check(ms and ms[0][2][0] == 'old_mod: s30206' and ms[0][3] == [0, 4],
          'a driver of the file whose device is not there: listed, said, ticked')
    check(open(own).read() == system.DRIVERS_OFF_HEADER + 'blacklist snd_virtuoso\n', 'unticked: its line is gone')

    # a file that cannot be written
    blocker = os.path.join(work, 'notafolder')
    write(blocker, '')
    s.DRIVERS_OFF = os.path.join(blocker, 'hades-drivers-off.conf')
    Dialog.shown.clear(); RUN.clear(); LOG.clear()
    Dialog.script = [[0]]
    s.set_drivers_off()
    check(('ok', 's30201', 's30209') in Dialog.shown and not [x for x in Dialog.shown if x[0] == 'yesno'] and RUN == [],
          'a file that cannot be written: said, no restart asked')
    check(any(l == 3 and 'were not written' in m for l, m in LOG), '... and the error in the log of Kodi')
    s.DRIVERS_OFF = own

    # nothing to offer
    s.SYS_ROOT = os.path.join(work, 'empty')
    os.remove(own)
    Dialog.shown.clear()
    s.set_drivers_off()
    check(Dialog.shown == [('ok', 's30201', 's30203')], 'a computer with nothing to offer: said, no list')
    s.SYS_ROOT = sysfs
    s.DRIVERS_OFF = None
    s.load_drivers_off()
    check(g.get('hidden') == 'true', 'hidden without the file of the setting in defaults')

    # ---- the helpers
    check(system.cmdline_kept_off('a modprobe.blacklist=snd-virtuoso,x modprobe.blacklist=y b=c') ==
          {'snd_virtuoso', 'x', 'y'}, 'modprobe.blacklist= of the command line, every one, with dashes as underscores')
    write(own, '# c\nblacklist a\noptions b c=1\nblacklist d e\nblacklist f # x\n  blacklist a\n')
    check(system.drivers_off(own) == ['a', 'f'], 'the file: blacklist lines only, each once')
    before = open(own).read()
    for bad in (['a b'], ['x;y'], ['../z']):
        try:
            system.write_drivers_off(own, bad)
            check(False, f'{bad!r} is not written')
        except ValueError:
            check(open(own).read() == before and sorted(os.listdir(user)) == ['hades-drivers-off.conf', 'xonar.conf'],
                  f'{bad!r}: not a module name, nothing written')
finally:
    shutil.rmtree(work, ignore_errors=True)

print('ALL PASSED' if fails == 0 else f'{fails} FAILED')
sys.exit(0 if fails == 0 else 1)
