# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.1): what the LibreELEC settings add-on says and offers of the sleeps that the computer did not come back from
# (LibreELEC-settings-9997: hades_sleep.py, System > Sleep > "USB4 port during sleep"), with stand-ins for Kodi and the
# sleep-return.sh of packages/sysutils/hades-wake itself, over a /sys of files: the news of each kind said once and only
# while Kodi rests, what is proposed and what a closed question changes, the setting shown only where there is something
# to choose, each of its choices and what it says of the automatic one; and its texts.
# usage: sleep_settings_test.py <the add-on: its folder with resources/> <sleep-return.sh>
import os
import re
import shutil
import sys
import tempfile
import types

ADDON, SCRIPT = sys.argv[1:3]
LIB = os.path.join(ADDON, 'resources', 'lib')
IDS = [*range(35215, 35225), 35290, 35291]
fails = 0


def check(ok, text):
    global fails
    fails += 0 if ok else 1
    print(('ok:   ' if ok else 'FAIL: ') + text)


# ---- the texts
def texts(lang):
    path = os.path.join(ADDON, 'resources', 'language', f'resource.language.{lang}', 'strings.po')
    with open(path, encoding='utf-8') as f:
        found = re.findall(r'^msgctxt "#(\d+)"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"$', f.read(), re.M)
    return {int(n): (a, b) for n, a, b in found if int(n) in IDS}, len([n for n, _, _ in found if int(n) in IDS])


english, count = texts('en_gb')
check(count == len(IDS) == len(english), 'en_gb: the texts, once each')
spanish, count = texts('es_es')
check(count == len(IDS) and all(spanish[n][0] == english[n][0] and spanish[n][1] for n in IDS), 'es_es: each one, of the same English')
check(all(re.findall('%s', b) == re.findall('%s', a) for a, b in spanish.values()), 'es_es: the same places for words')
check(not any(w in a.lower() for a, _ in english.values() for w in ('error', 'fail', 'broken', 'not compatible', 'crash')),
      'nothing in them reads as a verdict on the PC')


# ---- stand-ins for Kodi
class Dialog:
    script, shown = [], []

    def ok(self, h, t):
        Dialog.shown.append(('ok', h, t))

    def yesno(self, h, t, **kw):
        Dialog.shown.append(('yesno', h, t, kw))
        return Dialog.script.pop(0) if Dialog.script else None

    def select(self, h, items, preselect=-1, **kw):
        Dialog.shown.append(('select', h, list(items), preselect))
        return Dialog.script.pop(0) if Dialog.script else -1


KODI = {'playing': False, 'window': 10000, 'dialog': 9999, 'idle': 60, 'value': 3, 'takes': True}


def json_rpc(text):
    import json
    q = json.loads(text)
    if q['params'].get('setting') != 'powermanagement.shutdownstate':
        return '{"error": {}}'
    if q['method'] == 'Settings.SetSettingValue':
        if KODI['takes']:
            KODI['value'] = q['params']['value']
        return json.dumps({'result': KODI['takes']})
    return json.dumps({'result': {'value': KODI['value']}} if KODI['value'] is not None else {'error': {}})


LOG = []
log = types.SimpleNamespace(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
                            log_function=lambda *a, **k: (lambda f: f))
xbmc = types.SimpleNamespace(getLocalizedString=lambda n: f'k{n}', executebuiltin=lambda s: None, Monitor=object,
                             executeJSONRPC=json_rpc, Player=lambda: types.SimpleNamespace(isPlaying=lambda: KODI['playing']),
                             getCondVisibility=lambda c: False, getGlobalIdleTime=lambda: KODI['idle'])
xbmcgui = types.SimpleNamespace(Dialog=Dialog, Window=object, DialogProgress=object, DialogProgressBG=object,
                                DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10, ListItem=object,
                                getCurrentWindowId=lambda: KODI['window'], getCurrentWindowDialogId=lambda: KODI['dialog'])
oe = types.SimpleNamespace(_=lambda n: f's{n}' + (' %s' if n in (35220, 35221, 35222, 35290) else ''), notify=lambda *a, **k: None,
                           read_setting=lambda *a: 'done', write_setting=lambda *a: None, xbmcm=None, winOeMain=None, dictModules={})
for name, mod in (('xbmc', xbmc), ('xbmcgui', xbmcgui), ('log', log), ('oe', oe), ('hostname', types.SimpleNamespace()),
                  ('timezone', types.SimpleNamespace()), ('os_tools', types.SimpleNamespace(execute=lambda *a, **k: None))):
    sys.modules[name] = mod
sys.dont_write_bytecode = True
sys.path[:0] = [LIB, os.path.join(LIB, 'modules')]
import defaults  # noqa: E402
import hades_sleep  # noqa: E402
import system  # noqa: E402

work = tempfile.mkdtemp(prefix='sleep-settings-')


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)


try:
    check(defaults.system.get('SLEEP_RETURN') == hades_sleep.HELPER == '/usr/lib/hades-wake/sleep-return.sh',
          'the script where hades-wake installs it')
    helper = os.path.join(work, 'sleep-return.sh')
    # (the script itself, with the folders of the test, as nothing of the environment of Kodi gets to it)
    write(helper, f'export HADES_SYSFS={work}/sys HADES_RUN={work} HADES_KMSG={work}/kmsg HADES_SLEEPS={work}/sleeps '
                  f'HADES_BOOT_ID={work}/boot HADES_DMESG="cat {work}/dmesg" HADES_MODPROBE=true HADES_UPTIME={work}/uptime '
                  f'HADES_RELEASE={work}/release\nsystemctl() {{ cat {work}/jobs; }}\nusleep() {{ sleep 0.05; }}\n'
                  f'[ ! -e {work}/broken ] || exit 1\n. {os.path.abspath(SCRIPT)}\n')
    hades_sleep.HELPER = helper
    write(f'{work}/dmesg', '')
    write(f'{work}/uptime', '7.31 20.02\n')
    write(f'{work}/release', 'x\n')
    button = 'x86/amd: Previous system reset reason [0x00000002]: power button was pressed for 4 seconds\n'

    def pc(controller=True):
        shutil.rmtree(f'{work}/sys', ignore_errors=True)
        shutil.rmtree(f'{work}/sleeps', ignore_errors=True)
        write(f'{work}/sys/class/dmi/id/board_name', 'D12 Ultra\n')
        if controller:
            usb4 = f'{work}/sys/bus/pci/devices/0000:65:00.6'
            write(f'{usb4}/class', '0x0c0340\n')
            write(f'{usb4}/vendor', '0x1022\n')
            os.symlink('../../../bus/pci/drivers/thunderbolt', f'{usb4}/driver')

    def hang():
        write(f'{work}/boot', 'one\n')
        hades_sleep.helper('pre', 'suspend')
        write(f'{work}/boot', 'two\n')
        write(f'{work}/dmesg', button)
        hades_sleep.helper('start')

    def said(*answers, **kodi):
        KODI.update({'playing': False, 'window': 10000, 'dialog': 9999, 'idle': 60, 'value': 3, 'takes': True})
        KODI.update(kodi)
        Dialog.script[:], Dialog.shown[:] = list(answers), []
        return hades_sleep.propose()

    s = system.system(None)
    s.SLEEP_RETURN = helper
    entry = s.struct['sleep']['settings']['usb4_sleep']

    def shown():
        s.load_usb4_sleep()
        return None if entry.get('hidden') == 'true' else entry['name']

    # ---- a PC that comes back
    pc()
    check(said() == 'nothing to say' and not Dialog.shown, 'a PC that comes back: nothing is said')
    check(shown() == 's35215 (s33781)', 'with a USB4 controller of AMD: the setting, on Automatic')
    pc(controller=False)
    check(shown() is None and s.set_usb4_sleep() is None and not Dialog.shown, 'without one: no setting, and nothing to choose')

    # ---- the port was the cause, as far as is known
    pc()
    hang()
    check(said(playing=True) == said(window=10025) == said(dialog=10100) == said(idle=1) == 'not resting' and not Dialog.shown,
          'not while something plays, in another window, over a dialog, or while keys are pressed')
    check(said() == 'told, usb4' and Dialog.shown == [('ok', 's34100', 's35220 s32002 > s34100')],
          f'then what was changed, and where: {Dialog.shown}')
    check(said() == 'nothing to say' and not Dialog.shown, 'said once')
    check(shown() == 's35215 (s35219)', 'the setting says that Automatic has it off during sleep')

    # ---- (3.1.1) the one that turned on again right after it was turned off, once it had slept
    def leaves(how, after):
        write(f'{work}/boot', 'two\n')
        write(f'{work}/jobs', f'  7 {how}.target  start  waiting\n')
        clock = f'{work}/sys/class/rtc/rtc0/since_epoch'
        write(clock, '1800000000\n')
        hades_sleep.helper('off')
        write(f'{work}/boot', 'three\n')
        write(clock, f'{1800000000 + after + 7}\n')
        hades_sleep.helper('start')

    keeps = shutil.copytree(f'{work}/sleeps', f'{work}/kept')
    pc()
    leaves('reboot', 20)
    write(f'{work}/boot', 'two\n')
    hades_sleep.helper('pre', 'suspend')
    hades_sleep.helper('post', 'suspend')
    leaves('poweroff', 21)
    check(said() == 'told, on' and Dialog.shown == [('ok', 's34100', 's35290 s32002 > s34100')] and said() == 'nothing to say',
          f'one that turned on again right after it was turned off: what was changed, and where, once: {Dialog.shown}')
    known = hades_sleep.state()
    check(shown() == 's35215 (s35219)' and (known['on'], known['plain']) == (1, 0), f'and the setting says so ({known})')
    shutil.rmtree(f'{work}/sleeps')
    os.rename(keeps, f'{work}/sleeps')

    # ---- it was not
    hang()
    check(said(True) == 'told, off' and KODI['value'] == 1 and Dialog.shown[0][:3] == ('yesno', 's34100', 's35221 k5 > k13000 > k14095 > k13008')
          and Dialog.shown[0][3] == {'nolabel': 's35224', 'yeslabel': 's35223', 'defaultbutton': 10},
          f'turned off from now on, with a yes: {Dialog.shown}')
    check(shown() == 's35215 (s33781)', 'and the port is on again')
    pc(controller=False)
    hang()
    check(said(False) == 'told, suspend' and KODI['value'] == 3, 'no, or a question that something else closes: as it was')
    pc(controller=False)
    hang()
    check(said(value=1) == 'told' and Dialog.shown == [('ok', 's34100', 's35222 k5 > k13000 > k14095 > k13008')] and KODI['value'] == 1,
          'where Kodi does not suspend by itself, how to turn it off, and nothing is asked')
    pc(controller=False)
    hang()
    check(said(True, takes=False) == 'told, not set' and Dialog.shown[-1][0] == 'ok', 'a setting that Kodi does not take: where it is')
    pc(controller=False)
    hang()
    write(f'{work}/broken', '')
    check(said() == 'nothing to say', 'a script that does not answer: nothing')
    os.remove(f'{work}/broken')

    # ---- the choice
    pc()

    def choose(answer):
        Dialog.script[:], Dialog.shown[:] = [answer], []
        s.set_usb4_sleep()
        return Dialog.shown

    check(choose(2) == [('select', 's35215', ['s33781', 's35217', 's35218'], 0)] and shown() == 's35215 (s35218)' and
          hades_sleep.state()['by'] == 'person', 'off during sleep, chosen')
    check(choose(1)[0][3] == 2 and shown() == 's35215 (s35217)', 'always on; the one that holds has the focus')
    check(choose(-1)[0][3] == 1 and shown() == 's35215 (s35217)', 'a closed list changes nothing')
    hang()
    check(said(False) == 'told, suspend' and shown() == 's35215 (s35217)', 'the choice is not changed when the PC hangs')
    check(choose(0) and shown() == 's35215 (s33781)' and not hades_sleep.state()['by'], 'Automatic again')
    pc(controller=False)
    hades_sleep.helper('usb4', 'without')
    check(shown() == 's35215 (s35218)', 'what somebody chose is shown without the controller too')
    pc()
    write(f'{work}/sleeps', '')
    check(choose(2)[-1] == ('ok', 's35215', 's34107') and shown() == 's35215 (s33781)', 'a choice that cannot be kept is said')
    os.remove(f'{work}/sleeps')
    s.SLEEP_RETURN = os.path.join(work, 'none')
    check(shown() is None, 'a system without the script: no setting')
    check(not [m for l, m in LOG if l == 3 and 'exit status' not in m], f'no other error in the log: {[m for l, m in LOG if l == 3]}')
finally:
    shutil.rmtree(work, ignore_errors=True)
print('ALL PASSED' if not fails else f'{fails} FAILED')
sys.exit(1 if fails else 0)
