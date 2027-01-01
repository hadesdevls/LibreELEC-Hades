#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""check_verdict_test.py <resources/lib of the LibreELEC settings add-on> <Kodi tree>: the sentence of the player
information as Check picture and sound says it (hades_check.picture_lines(), with stand-ins for Kodi): every code of the
sentence that Estuary's Variables.xml has is in the table SUM of hades_check.py with the same string of Estuary, and
the frames that Kodi lost in steady playback (frames_dropped, frames_skipped: their number first; frames_gpu: the
percent after; frames_buffering) are said, never taken for "as intended"; (2.0) every code of what to do that
Variables.xml has (HadesSumTodoVar) is in the table TODO with the same string, and is said (LibreELEC-settings-9250);
every sentence of HadesSumSubVar, also those Estuary chooses by the argument of the code (second_view,
hdr10plus_not_dv), is what Check picture and sound says for that code and argument, and a code that is not "as intended" is
never said as "as intended" (LibreELEC-settings-9440); the words that are Kodi's own strings ($LOCALIZE) are said with
them, those of a connection that brings less than the video needs (LibreELEC-settings-9920), and those of an HDR10+
video that goes out as HDR10, its heading too (LibreELEC-settings-9942); every heading of HadesSumHeadVar is that of
the page (LibreELEC-settings-9994); Estuary's sentence of what to do for HDR played as SDR
(#52597) names Settings > System > HDR, where the setting is, in every language of the skin; (3.1) every text that the
add-on asks for by its number is there, in the add-on, in Kodi or in Estuary.
Prints ok:/FAIL: lines and ALL PASSED last."""
import ast
import glob
import importlib
import os
import re
import sys
import types
import xml.etree.ElementTree as ET

LIB, KODI = sys.argv[1], sys.argv[2]
fails = 0


def check(ok, text):
    global fails
    print(('ok: ' if ok else 'FAIL: ') + text)
    fails += not ok


# stand-ins for Kodi's modules, as the other tests of the add-on have them
for name in ('xbmc', 'xbmcgui', 'xbmcaddon', 'xbmcvfs'):
    m = types.ModuleType(name)
    m.getLocalizedString = lambda i: '#%d' % i
    m.log = lambda *a, **k: None
    m.LOGINFO = m.LOGWARNING = m.LOGERROR = m.LOGDEBUG = 0
    m.translatePath = lambda p: p
    m.executeJSONRPC = lambda q: '{"result": {}}'
    m.getInfoLabel = lambda l: ''
    m.getCondVisibility = lambda c: False

    class Addon:
        def __init__(self, *a, **k):
            pass

        def getLocalizedString(self, i):
            return '#%d' % i

        def getAddonInfo(self, k):
            return ''

    m.Addon = Addon
    sys.modules[name] = m
sys.path.insert(0, LIB)
hc = importlib.import_module('hades_check')

variables = open(KODI + '/addons/skin.estuary/xml/Variables.xml', encoding='utf-8').read()
pairs = re.findall(r'Property\(hades\.sum\.code\),(\w+)\)">[^<]*?\$ADDON\[skin\.estuary (\d+)\]', variables)
check(len(pairs) >= 10, f'the codes of the sentence in Variables.xml ({len(pairs)})')
for code, sid in pairs:
    check(hc.SUM.get(code) == int(sid), f'{code}: SUM has string {hc.SUM.get(code)}, Variables.xml {sid}')
todos = re.findall(r'Property\(hades\.sum\.todo\),(\w+)\)">\$ADDON\[skin\.estuary (\d+)\]', variables)
check(len(todos) >= 10, f'the codes of what to do in Variables.xml ({len(todos)})')
for code, sid in todos:
    check(hc.TODO.get(code) == int(sid), f'what to do, {code}: TODO has string {hc.TODO.get(code)}, Variables.xml {sid}')
# ... and what is said with Kodi's own strings
own = re.findall(r'Property\(hades\.sum\.(code|todo)\),(\w+)\)">\$LOCALIZE\[(\d+)\]', variables)
check(len(own) >= 4, f'the codes that are said with the strings of Kodi ({len(own)})')
for prop, code, sid in own:
    table = getattr(hc, 'SUM_KODI' if prop == 'code' else 'TODO_KODI', {})
    check(table.get(code) == int(sid), f"{prop} {code}, Kodi's own words: string {table.get(code)}, Variables.xml {sid}")
# (3.0) ... and every heading, which the page chooses by hades.sum.head
heads = re.findall(r'Property\(hades\.sum\.head\),(\w+)\)">\$(ADDON|LOCALIZE)\[(?:skin\.estuary )?(\d+)\]', variables)
check(len(heads) >= 10 and ('hdr10plus_hdr10', 'LOCALIZE', '66634') in heads, f'the headings of the page ({len(heads)})')
for code, whose, sid in heads:
    top = hc.picture_lines('hdr10', {'hades.sum.head': code}, None)[0]
    check(top == [('e' if whose == 'ADDON' else 'k', int(sid))], f'heading {code}: string {sid}, as the page ({top})')


def said(code, arg):
    info = {'hades.sum.head': 'hdr10', 'hades.sum.code': code, 'hades.sum.arg': arg, 'hades.sum.todo': ''}
    lines = hc.picture_lines('hdr10', info, None)
    return [part for line in lines for part in line]


for code in ('frames_dropped', 'frames_skipped'):
    s = said(code, '12')
    check(('t', '12 ') in s and ('e', hc.SUM.get(code, -1)) in s and ('e', hc.SUM['ok']) not in s,
          f'{code}: the number, then its sentence, never "as intended" ({s})')
s = said('frames_gpu', '97')
check(('e', hc.SUM.get('frames_gpu', -1)) in s and ('t', ' 97 %.') in s and ('e', hc.SUM['ok']) not in s,
      f'frames_gpu: its sentence, then the percent ({s})')
s = said('frames_buffering', '')
check(('e', hc.SUM.get('frames_buffering', -1)) in s and ('e', hc.SUM['ok']) not in s, f'frames_buffering: its sentence ({s})')
info = {'hades.sum.head': 'hdr10', 'hades.sum.code': 'source_slow', 'hades.sum.arg': '',
        'hades.sum.todo': 'lowerbitrate'}
s = [part for line in hc.picture_lines('hdr10', info, None) for part in line]
check([part for part in s if part[0] == 'k'] == [('k', 66140), ('k', 66141)] and ('e', hc.SUM['ok']) not in s,
      f'source_slow: the connection brings less than the video needs, and what to do ({s})')
info = {'hades.sum.head': 'hdr10plus_hdr10', 'hades.sum.code': 'hdr10plus_not_sent', 'hades.sum.arg': 'display',
        'hades.sum.todo': 'hdr10plusdv'}
s = hc.picture_lines('hdr10', info, None)
check(s[:2] == [[('k', 66634)], [('k', 66635), ('t', ' '), ('k', 66640)]],
      f'an HDR10+ video that goes out as HDR10: the heading, why, and what to do, each with its own full stop ({s})')
s = said('', '')
check(('e', hc.SUM['ok']) in s, 'nothing to say: "as intended", as before')
info = {'hades.sum.head': 'hdr_lost', 'hades.sum.code': 'hdr_not_sent', 'hades.sum.arg': 'noprop',
        'hades.sum.todo': 'hdrgmp'}
s = [part for line in hc.picture_lines('hdr10', info, None) for part in line]
check(('e', hc.SUM['hdr_not_sent']) in s and ('e', 64550) in s,
      f'an HDR video on a connector without HDR property, the Intel setting offered: it is what to do ({s})')

# (2.0) every value of HadesSumSubVar, as the page chooses it (the code, and the argument where its condition names
# one): Check picture and sound says the same first string of Estuary, and "as intended" only where that is the string;
# the reason of Dolby Vision, where the sentence has it, from hades.dv.reason (here: edid)
sub = re.search(r'<variable name="HadesSumSubVar">(.*?)</variable>', variables, re.S)
values = re.findall(r'<value condition="String\.IsEqual\(Window\(Home\)\.Property\(hades\.sum\.code\),(\w+)\)'
                    r'(?: \+ String\.IsEqual\(Window\(Home\)\.Property\(hades\.sum\.arg\),(\w+)\))?">'
                    r'[^<]*?\$(ADDON|LOCALIZE)\[(?:skin\.estuary )?(\d+)\]([^<]*)</value>', sub.group(1) if sub else '')
check(sub is not None and len(values) == sub.group(1).count('<value '),
      f'every sentence of HadesSumSubVar read ({len(values)})')
for code, arg, whose, sid, rest in values:
    kind = 'e' if whose == 'ADDON' else 'k'
    info = {'hades.sum.head': 'hdr10', 'hades.sum.code': code, 'hades.sum.arg': arg or '1', 'hades.sum.todo': '',
            'hades.dv.reason': 'edid'}
    s = [part for line in hc.picture_lines('hdr10', info, None) for part in line]
    told = f'{code}{"/" + arg if arg else ""}'
    if code == 'audio_decoded':
        # (a clip of the check has no sound: its sound is not said, on purpose)
        check(('e', int(sid)) not in s, f'{told}: not said, the clips of the check have no sound ({s})')
        continue
    check((kind, int(sid)) in s, f'{told}: Check picture and sound says string {sid}, as the page ({s})')
    if int(sid) != hc.SUM['ok']:
        check(('e', hc.SUM['ok']) not in s, f'{told}: never said as "as intended" ({s})')
    if 'HadesDVReasonVar' in rest:
        check(('e', hc.DV_REASON['edid']) in s, f'{told}: with the reason of Dolby Vision, as the page ({s})')
s = said('a_code_no_table_has', 'x')
check(('e', hc.SUM['ok']) not in s, f'a code no table has: not said as "as intended" ({s})')

# Both skins explain the same Dolby Vision decision. A newer or missing code uses
# the last, unconditional string. The diagnostic still needs the original code.
def dv_reasons(xml):
    entries, = ET.parse(os.path.join(KODI, xml)).iterfind(".//variable[@name='HadesDVReasonVar']")
    reasons = {}
    for value in entries[:-1]:
        match = re.fullmatch(r'String\.IsEqual\(Window\(Home\)\.Property\(hades\.dv\.reason\),(\w+)\)',
                             value.get('condition', ''))
        label = re.fullmatch(r'\$(ADDON\[skin\.estuary |LOCALIZE\[)(\d+)\]', value.text or '')
        if not match or not label or match[1] in reasons:
            raise ValueError(f'{xml}: unexpected or repeated reason {value.attrib}')
        reasons[match[1]] = ('e' if label[1].startswith('ADDON') else 'k', int(label[2]))
    check(len(reasons) >= 40 and reasons.get('unread') == ('e', 61922), f'{xml}: {len(reasons)} Dolby Vision reasons')
    check(entries[-1].get('condition') is None and entries[-1].text == '$ADDON[skin.estuary 51659]',
          f'{xml}: default reason for an unknown code')
    return reasons


reasons = dv_reasons('addons/skin.estuary/xml/Variables.xml')
check(reasons == dv_reasons('system/hades/HadesIncludes.xml'), 'Dolby Vision reasons match in other skins')
# (3.0: some of them are Kodi's own strings)
told = {**{r: ('e', i) for r, i in hc.DV_REASON.items()},
        **{r: ('k', i) for r, i in getattr(hc, 'DV_REASON_KODI', {}).items()}}
check(told == reasons, f'Dolby Vision reason differences: {sorted(reasons.items() ^ told.items())}')
for code, fmt in (('dv_not_native', 'dv81'), ('hdr10plus_not_dv', 'hdr10')):
    for reason, said_as in [*reasons.items(), ('', ('e', 51659)), ('future_reason', ('e', 51659))]:
        arg = 'nodv' if code == 'hdr10plus_not_dv' else ('edid' if reason else '')
        info = {'hades.sum.head': 'hdr10', 'hades.sum.code': code, 'hades.sum.arg': arg, 'hades.dv.reason': reason}
        lines = hc.picture_lines(fmt, info, None)
        check([('e', 52711), said_as, ('t', '.')] in lines, f'{code}/{reason!r}: reason {said_as[1]} ({lines})')
        if reason and fmt == 'dv81':
            check('dv.reason=' + reason in hc.picture_facts(fmt, info, None).split(),
                  f'{reason}: original code in the diagnostic report')
check(('e', 61922) in said('dv_not_native', 'unread'), 'Dolby Vision reason from the argument if absent')

# (2.0) a picture that looked pale because the user plays HDR as SDR: the setting is said where it is, System > HDR
# (videoscreen.hadeshdrassdr, Hades' category of label 63702), not System > Display where it was
s = [part for line in hc.picture_lines('hlg', {'hades.sum.head': 'hdr_as_sdr'}, 'pale') for part in line]
check(('f', hc.S['pale_hdr_as_sdr'], [('k', 61110), ('path', (5, 13000, 63702))]) in s,
      f'HDR played as SDR, a pale picture: "Play HDR videos as SDR" in Settings > System > HDR ({s})')
# (2.0) ... and what Estuary says to do for it (#52597, the code hdrassdr of HadesSumTodoVar), in every language of
# the skin: Settings > System > HDR as well, never System > Display. The name of that category is Kodi's string 63702,
# "HDR", which has no translation: the third step of the path is "HDR" in every language
SEPS = ',\u060c\u3001\uff0c\u1363\u104a '  # the comma of each script after the step (Thai: a space)
pos = sorted(glob.glob(os.path.join(KODI, 'addons/skin.estuary/language/resource.language.*/strings.po')))
msgid, said_in, wrong = None, 0, []
for po in pos:
    lang = os.path.basename(os.path.dirname(po))[len('resource.language.'):]
    m = re.search(r'msgctxt "#52597"\nmsgid "(.*)"\nmsgstr "(.*)"\n', open(po, encoding='utf-8').read())
    if not m:
        continue
    if lang == 'en_gb':
        msgid = m.group(1)
    text = m.group(2) or m.group(1)
    said_in += 1
    step = text[text.rindex(' > ') + 3:] if text.count(' > ') == 2 else ''
    if not (step.startswith('HDR') and step[3:4] in SEPS):
        wrong.append(f'{lang}: {step[:20]!r}')
check(msgid is not None and '(Settings > System > HDR, Advanced level)' in msgid,
      f'#52597 in English: "Settings > System > HDR, Advanced level" ({msgid})')
check(said_in >= 60 and not wrong, f'#52597 in {said_in} languages names System > HDR (not so: {wrong[:8]})')

# (3.1) a string that is gone leaves a window without words, and nothing else says so: every number of the code that can
# be one of a string (30000 to 69999) is one, but these: actions of the remote (oe.py, oeWindows.py), 14 hours in seconds
# (hades_clock.py) and sizes of reads
NOT_TEXTS = {32768, 50400, 61448, 61453, 61467, 65535, 65536}
pos = [glob.glob(os.path.join(LIB, '../language/resource.language.en_gb/strings.po')) or
       glob.glob(os.path.join(LIB, '../../resources/language/resource.language.en_gb/strings.po')),
       [os.path.join(KODI, 'addons/resource.language.en_gb/resources/strings.po')],
       [os.path.join(KODI, 'addons/skin.estuary/language/resource.language.en_gb/strings.po')]]
texts = [{int(n) for po in p for n in re.findall(r'^msgctxt "#(\d+)"', open(po, encoding='utf-8').read(), re.M)} for p in pos]
asked = {}
for folder, _, files in os.walk(LIB):
    for name in files:
        if name.endswith('.py'):
            for node in ast.walk(ast.parse(open(os.path.join(folder, name), encoding='utf-8').read())):
                if isinstance(node, ast.Constant) and type(node.value) is int and 30000 <= node.value < 70000:
                    asked.setdefault(node.value, f'{name}:{node.lineno}')
gone = {n: where for n, where in asked.items() if n not in NOT_TEXTS and not any(n in t for t in texts)}
check(all(texts) and len(asked) >= 900 and not gone, f'every text that the add-on asks for is there: {len(asked)} ({gone})')
print('ALL PASSED' if not fails else f'FAILED ({fails})')
sys.exit(1 if fails else 0)
