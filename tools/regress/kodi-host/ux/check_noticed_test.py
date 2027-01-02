# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# Hades (3.1): "Performance and stability", a card of Check picture and sound (hades_noticed.py and hades_check_ui.py of
# LibreELEC-settings-9998), and "Alternative video decoding (AMD)" (System > Drivers), with stand-ins for Kodi, a
# /sys/class/drm of files and kernel logs with the lines of i915, xe and amdgpu: what counts and what does not, each kind
# of PC, what the card says and proposes, what a closed question changes, the summary, the setting; that kodi-config of
# LibreELEC reads the same file and writes the variable that Mesa reads, before the one of the user; what happened in the
# last video, as Kodi keeps it in memory, shown and kept nowhere else; and the texts.
# usage: check_noticed_test.py <the add-on: its folder with resources/> <kodi-config>
import os
import re
import shutil
import subprocess
import sys
import tempfile
import time
from types import SimpleNamespace as NS

ADDON, CONFIG = sys.argv[1:3]
LIB = os.path.join(ADDON, 'resources', 'lib')
IDS = [*range(35225, 35241), 35291]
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
    return [(int(n), a, b) for n, a, b in found if int(n) in IDS]


english = {n: a for n, a, _ in texts('en_gb')}
spanish = {n: b for n, a, b in texts('es_es') if english.get(n) == a}
check(len(texts('en_gb')) == len(texts('es_es')) == len(IDS) == len(english) == len(spanish) and all(spanish.values()),
      'the texts, once each, in English and in Spanish')
check(all(a.count('%s') == spanish[n].count('%s') for n, a in english.items()), 'the same places for words')


# ---- stand-ins for Kodi
class Dialog:
    script, shown = [], []

    def __getattr__(self, kind):
        def answer(*args, **kw):
            Dialog.shown.append((kind,) + args)
            return Dialog.script.pop(0) if kind in ('yesno', 'select') and Dialog.script else None
        return answer


class Window:
    said = {}

    def __init__(self, number):
        self.home = number == 10000

    def getProperty(self, key):
        return Window.said.get(key, '') if self.home else ''


NOTIFY, LOG = [], []
oe = NS(_=lambda n: english.get(n, f's{n}'), notify=lambda t, m, icon='': NOTIFY.append((t, m)), read_setting=lambda *a: None,
        write_setting=lambda *a: None, winOeMain=None, dictModules={},
        xbmcm=NS(abortRequested=lambda: False, waitForAbort=lambda t=0: False))
sys.modules.update(
    xbmc=NS(Player=NS, getLocalizedString=lambda n: f'k{n}', getInfoLabel=lambda k: '', getCondVisibility=lambda c: False,
            executebuiltin=lambda s: None, Monitor=object),
    xbmcaddon=NS(Addon=lambda n: NS()), oe=oe, hostname=NS(), timezone=NS(), os_tools=NS(execute=lambda *a, **k: None),
    xbmcgui=NS(Dialog=Dialog, DialogProgress=object, DialogProgressBG=object, Window=Window, ListItem=object,
               DLG_YESNO_YES_BTN=11, DLG_YESNO_NO_BTN=10),
    log=NS(INFO=1, WARNING=2, ERROR=3, DEBUG=0, log=lambda m, l=1: LOG.append((l, m)),
           log_function=lambda *a, **k: (lambda f: f)))
sys.dont_write_bytecode = True
sys.path[:0] = [LIB, os.path.join(LIB, 'modules')]
import defaults  # noqa: E402
import hades_check_ui  # noqa: E402
import hades_noticed as hn  # noqa: E402
import system  # noqa: E402

work = tempfile.mkdtemp(prefix='check-noticed-')
# (as the kernel says them: i915 and xe, intel_fifo_underrun.c; amdgpu, amdgpu_job.c)
UNDERRUN = 'i915 0000:00:02.0: [drm] *ERROR* CPU pipe A FIFO underrun: port,transcoder,'
PCH = 'xe 0000:00:02.0: [drm] *ERROR* PCH transcoder A FIFO underrun'
STOP = 'amdgpu 0000:c4:00.0: amdgpu: ring vcn_unified_0 timeout, signaled seq=1204, emitted seq=1206'
SOFT = 'amdgpu 0000:c4:00.0: amdgpu: ring vcn_dec_0 timeout, but soft recovered'
OTHERS = ['amdgpu 0000:c4:00.0: amdgpu: ring gfx_0.0.0 timeout, signaled seq=5, emitted seq=7',
          'amdgpu 0000:c4:00.0: amdgpu: Ring vcn_unified_0 reset succeeded', 'amdgpu: ring sdma0 timeout, but soft recovered',
          'amdgpu 0000:c4:00.0: amdgpu: ring vcn_unified_0 uses VM inv eng 0 on hub 8',
          'i915 0000:00:02.0: [drm] Disabling FBC due to FIFO underrun.']
SLEEPS = {'returned': 0, 'lost': 0, 'row': 0, 'out': 0, 'usb4': 'with', 'by': '', 'controller': 'none'}


def write(path, text):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    with open(path, 'w', encoding='utf-8') as f:
        f.write(text)


def cards(*those):
    '''A /sys/class/drm: (driver, generation of the video block or None)'''
    root = os.path.join(work, 'drm')
    shutil.rmtree(root, ignore_errors=True)
    os.makedirs(root)
    for n, (driver, vcn) in enumerate(those):
        os.makedirs(f'{root}/card{n}/device')
        os.symlink(f'../../../bus/pci/drivers/{driver}', f'{root}/card{n}/device/driver')
        if vcn is not None:
            write(f'{root}/card{n}/device/ip_discovery/die/0/UVD/0/major', f'{vcn}\n')
    return root


def look(root, since=(), boot=None, **sleeps):
    '''since: the lines since Kodi started (at 1000); boot: those since the start of the PC'''
    asked = []

    def lines(epoch):
        asked.append(epoch)
        return list(boot if epoch == 0 and boot is not None else since)
    return hn.look(root, lines, lambda: dict(SLEEPS, **sleeps), lambda: 1000), asked


try:
    card = hades_check_ui.CheckSetup(work, work)
    option = os.path.join(work, 'cache', 'hades-amd-decode')
    check(defaults.system['AMD_DECODE'] == f'{defaults.CONFIG_CACHE}/hades-amd-decode', 'the file of the setting, with the others')
    defaults.system['AMD_DECODE'] = option
    WHERE = 's32002 > s30200 > Alternative video decoding (AMD)'

    def shown(seen, *answers):
        Dialog.script[:], Dialog.shown[:], NOTIFY[:], card.results[:] = list(answers), [], [], []
        card.noticed('card', seen)
        return Dialog.shown[0][2].split('\n')

    def says(n, *words):
        text = english[n]
        for w in words:
            text = text.replace('%s', w, 1)
        return text

    # ---- Intel
    root = cards(('i915', None))
    seen, asked = look(root, [UNDERRUN, PCH, UNDERRUN] + OTHERS, [UNDERRUN] * 9)
    check((seen['intel'], seen['amd'], seen['underruns'], seen['stops'], asked) == (True, False, 3, 0, [1000]),
          f'Intel: those of a pipe and of the PCH, since Kodi started, and no other line: {seen}, {asked}')
    check(shown(seen) == [says(35227, '3', 'k5 > k13000 > k14220 > k169')], 'what it can look like, and what to do')
    check(shown(look(cards(('xe', None)))[0]) == [says(35226)], 'xe, with nothing in the log: on time')
    # ---- AMD
    apu = cards(('amdgpu', 4))
    seen, asked = look(apu, [], [STOP, SOFT, STOP] + OTHERS)
    check((seen['intel'], seen['stops'], seen['rings'], asked) == (False, 3, ['vcn_dec_0', 'vcn_unified_0'], [0]),
          f'AMD: the stops of the video decoder since the start of the PC, and no other ring: {seen}')
    said = shown(seen, False)
    check(said == [says(35229, '3'), says(35230, WHERE)] and Dialog.shown[1] == ('yesno', 'card', says(35239, WHERE)) and
          not os.path.exists(option) and not NOTIFY, f'the other way of decoding, asked about; no, or closed, changes nothing: {Dialog.shown}')
    shown(seen, True)
    check(os.path.exists(option) and NOTIFY == [(english[35237], english[35240])], 'yes: from the next start')
    check(shown(seen) == [says(35229, '3'), says(35231, 'k5 > k14200 > k14215 > k13426')] and len(Dialog.shown) == 1,
          'with it on already: the processor, and no question')
    os.remove(option)
    for vcn in (None, 1, 2, 5):
        check(shown(look(cards(('amdgpu', vcn)), [], [STOP])[0])[1] == says(35231, 'k5 > k14200 > k14215 > k13426') and
              len(Dialog.shown) == 1, f'a card where it is no other way (its video block: {vcn}): not proposed')
    check(shown(look(cards(('amdgpu', 4)))[0]) == [says(35228)] and len(Dialog.shown) == 1, 'a decoder that never stopped')
    # ---- another card, and both
    check(shown(look(cards(('nvidia', None)), [UNDERRUN, STOP])[0]) == [says(35236)], 'NVIDIA, with nothing to note')
    check(shown(look(cards(('i915', None), ('amdgpu', 3)))[0]) == [says(35226), '', says(35228)],
          'two cards: a line of each, and a blank one between')
    check(shown(look(cards())[0]) == [says(35236)], 'no card with a driver')
    # ---- sleep
    check(shown(look(cards(('i915', None)), [UNDERRUN], returned=3, lost=1, row=1)[0]) == [
        says(35227, '1', 'k5 > k13000 > k14220 > k169'), '', says(35233, '1', '4'), says(35235, 'k5 > k13000 > k14095 > k13008')],
          'a blank line between two subjects, and none inside one')
    none = cards()
    check(shown(look(none, returned=12)[0]) == [says(35232, '12')], 'every sleep ended well')
    check(shown(look(none, returned=3, lost=1)[0]) == [says(35233, '1', '4')], 'one did not, long ago')
    check(shown(look(none, returned=3, on=2, plain=1)[0]) == [says(35232, '3'), '', says(35291, '3')],
          '(3.1.1) the PC was on again right after it was turned off, after a sleep or without one')
    check(shown(look(none, returned=3, lost=2, row=1)[0]) == [says(35233, '2', '5'), says(35235, 'k5 > k13000 > k14095 > k13008')],
          'the last one did not: what can be done')
    check(shown(look(none, returned=9, lost=1, out=8, usb4='without')[0]) == [says(35233, '1', '10'), says(35234, '8')],
          'with the USB4 port off since then')
    # ---- the summary of a diagnostic report
    shown(look(cards(('amdgpu', 4)), [], [STOP], returned=2, lost=1, out=1, usb4='without', by='hades', controller='bound')[0], False)
    check(card.results[0]['facts'] == 'how it runs: underruns=no Intel card; decoder stops=1 (vcn_unified_0), video block=4, '
          'alternative=off; sleeps returned=2, lost=1, in a row=0, USB4 controller=bound, driver during sleep=without by hades, '
          'sleeps without it=1; on again right after it was turned off=0 after a sleep, 0 without one', f'the summary: {card.results[0]["facts"]}')
    check(card.entries()[-1][0] == 35225, 'a card of the list, the last one')
    # ---- the last video
    Window.said['hades.last.events'] = (
        'A film [2160p]\n\t\tLost: 3 in 90 min\t\n1:12:30\tshape\tThe picture changes to 1.90:1\t\n0:40:12\t\tLost: 3\tThe graphics were busy')
    LOG[:] = []
    none = cards()
    said = shown(look(none, returned=12)[0])
    check(said == [says(35232, '12'), '', 'k568: A film [2160p]', 'Lost: 3 in 90 min', '1:12:30    The picture changes to 1.90:1',
                   '0:40:12    Lost: 3. The graphics were busy'], f'what happened in the last video, the last thing first: {said}')
    check('film' not in repr(card.results) + repr(LOG) and 'Lost' not in repr(card.results) + repr(LOG),
          'what somebody watched goes in no result and in no log')
    Window.said['hades.last.events'] = '\n\t\tLost: 0 in 40 sec\t'
    check(shown(look(none)[0]) == [says(35236), '', 'k568', 'Lost: 0 in 40 sec'], 'one without a name, to which nothing happened')
    Window.said.clear()
    check(shown(look(none)[0]) == [says(35236)], 'none has played yet, or it was in another profile')
    # ---- since when
    now = time.time()
    check(now - 3600 * 24 * 400 < hn.kodi_started() <= now + 1, 'when this process started, as a date')
    check(hn.kodi_started(os.path.join(work, 'none')) == 0, 'where that cannot be told: the whole log')

    # ---- System > Drivers
    s = system.system(None)
    s.AMD_DECODE = option
    entry = s.struct['drivers']['settings']['amd_decode']

    def offered(root):
        real = hn.has_alternative
        system.hades_noticed.has_alternative = lambda: real(root)
        try:
            s.load_amd_decode()
        finally:
            system.hades_noticed.has_alternative = real
        return None if entry.get('hidden') == 'true' else entry['value']

    class Item:
        def __init__(self, value):
            self.value = value

        def getProperty(self, key):
            return self.value

        def setProperty(self, key, value):
            self.value = value

    check([offered(cards(('amdgpu', v))) for v in (2, 3, 4, 5)] + [offered(cards(('i915', None)))] == [None, '0', '0', None, None],
          'the setting only where it is another way, and off')
    s.set_amd_decode(Item('1'))
    check(os.path.exists(option) and offered(cards(('amdgpu', 4))) == '1' and offered(none) == '1',
          'on, and shown while it is, on any PC')
    s.set_amd_decode(Item('0'))
    check(not os.path.exists(option) and offered(cards(('amdgpu', 4))) == '0', 'and off')
    write(os.path.join(work, 'file'), '')
    s.AMD_DECODE = os.path.join(work, 'file', 'option')
    item = Item('1')
    Dialog.shown[:] = []
    s.set_amd_decode(item)
    check(item.value == '0' and Dialog.shown == [('ok', english[35237], 's34107')], 'a setting that cannot be kept is said')

    # ---- kodi-config: the same file, the variable of Mesa, and what the user has in kodi.conf after it
    with open(CONFIG, encoding='utf-8') as f:
        text = f.read()
    part = re.search(r'^# Hades: the alternative way of decoding video on AMD.*?^fi$', text, re.M | re.S)
    check(part is not None and text.index('AMD_DEBUG') < text.index('cat /storage/.config/kodi.conf'), 'kodi-config has it before the kodi.conf of the user')
    if part:
        home, out = os.path.join(work, 'home'), os.path.join(work, 'kodi.conf')
        script = part.group(0).replace('/run/libreelec/kodi.conf', out)
        write(out, 'KODI_ARGS=""\n')
        got = []
        for _ in range(2):
            subprocess.run(['sh', '-c', script], env={'HOME': home, 'PATH': '/usr/bin'}, check=True)
            with open(out, encoding='utf-8') as f:
                got.append(f.read())
            hn.set_alternative(home + defaults.CONFIG_CACHE.replace('/storage', '', 1) + '/hades-amd-decode', True)
        check(got == ['KODI_ARGS=""\n', 'KODI_ARGS=""\nAMD_DEBUG=nodectier2\n'], f'the variable with the setting, and not without: {got}')
finally:
    shutil.rmtree(work, ignore_errors=True)
print('ALL PASSED' if not fails else f'{fails} FAILED')
sys.exit(1 if fails else 0)
