# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# usage: validate_hades_dialog.py <Kodi tree>: checks of the generated pages of Hades for other skins (system/hades)
import os, re, sys
import xml.etree.ElementTree as ET

if len(sys.argv) < 2:
    sys.exit('usage: validate_hades_dialog.py <Kodi tree>')
ROOT = sys.argv[1]
if not ROOT.endswith('/'):
    ROOT += '/'
H = ROOT + 'system/hades/'
fails = []
for f in ('DialogHadesPlayerInfo.xml', 'HadesIncludes.xml'):
    try:
        ET.parse(H + f)
    except Exception as e:
        fails.append('%s is not well-formed: %s' % (f, e))
if fails:
    print('\n'.join(fails)); sys.exit(1)
dialog = open(H + 'DialogHadesPlayerInfo.xml', encoding='utf-8').read()
incl = open(H + 'HadesIncludes.xml', encoding='utf-8').read()
estuary = set(int(x) for x in re.findall(r'msgctxt "#(\d+)"', open(ROOT + 'addons/skin.estuary/language/resource.language.en_gb/strings.po', encoding='utf-8').read()))
core = set(int(x) for x in re.findall(r'msgctxt "#(\d+)"', open(ROOT + 'addons/resource.language.en_gb/resources/strings.po', encoding='utf-8').read()))
text = dialog + incl
# Kodi loads these definitions into every skin. Variables keep the first
# definition while a later map can replace an existing map of that skin.
for definition in ET.fromstring(incl):
    name = definition.get('name', '')
    if definition.tag in ('variable', 'map', 'include') and not name.startswith('Hades'):
        fails.append('shared %s %r can collide with a skin' % (definition.tag, name))
for n in sorted(set(int(x) for x in re.findall(r'\$ADDON\[skin\.estuary (\d+)\]', text))):
    if n not in estuary:
        fails.append('$ADDON[skin.estuary %d] is not an Estuary string' % n)
for n in sorted(set(int(x) for x in re.findall(r'\$LOCALIZE\[(\d+)\]', text))):
    if n in estuary and n not in core:
        fails.append('$LOCALIZE[%d] is an Estuary string that a skin without it cannot read' % n)
    if n not in estuary and n not in core:
        fails.append('$LOCALIZE[%d] is nobody\'s' % n)
defined = set(re.findall(r'<variable name="(\w+)"', incl))
for n in sorted(set(re.findall(r'\$(?:ESC)?VAR\[\s*(\w+)', text))):
    if n not in defined:
        fails.append('$VAR[%s] is not defined in HadesIncludes.xml' % n)
maps = set(re.findall(r'<map name="(\w+)"', incl))
for n in sorted(set(re.findall(r'\$MAP\[\s*(\w+)', text))):
    if n not in maps:
        fails.append('$MAP[%s] is not defined in HadesIncludes.xml' % n)
for t in sorted(set(re.findall(r'special://xbmc/system/hades/([\w.\-/]+)', text))):
    if not os.path.isfile(H + t):
        fails.append('texture %s is not in system/hades' % t)
for t in sorted(os.listdir(H) + ['shapes/' + f for f in os.listdir(H + 'shapes')]):
    if t.endswith('.png') and 'special://xbmc/system/hades/' + t not in text:
        fails.append('%s is in system/hades and nothing uses it' % t)
for t in re.findall(r'<texture[^>]*>([^<$]*)</texture', dialog):
    if t.strip() and not t.startswith('special://'):
        fails.append('texture %r is not from system/hades' % t)
if 'PlayerInfoDialogFocus' in text:
    fails.append('the page property of Estuary is still in the generated files')
if '$INCLUDE' in text or '<include content=' in dialog:
    fails.append('an include is left unexpanded in the dialog')
# the tab of live TV and its page are not here; the six tabs are
for tid in ('5556', '5557', '5555', '5558', '5559', '5554'):
    if 'id="%s"' % tid not in dialog:
        fails.append('tab %s is missing' % tid)
if 'id="5551"' in dialog:
    fails.append('the tab of live TV is in the dialog of Hades')
if 'PVR.ActStream' in dialog:
    fails.append('the page of live TV is in the dialog of Hades')
# the output of this video: PlayerControl(HadesDVOutput) runs from a button that the overview (page 5556) and the Dolby
# Vision page (5555) both show (a button on each page, or one that no page condition hides), only where a choice is
# there; OK on a tab may run it too, only on those two tabs and only where a choice is there; nothing else runs it
ACTION, CHOICE = 'PlayerControl(HadesDVOutput)', '!String.IsEmpty(Player.Process(videodvoutputchoice))'
droot = ET.fromstring(dialog)
dparent = {c: q for q in droot.iter() for c in q}
PAGE = r'(?:HadesPlayerInfoPage|PlayerInfoDialogFocus)\),(\d+)\)'


def visibles(c):
    # the conditions of a control and of the groups it is in
    vis, q = [], c
    while q is not None:
        if q.tag == 'control':
            vis += [(v.text or '').strip() for v in q.findall('visible')]
        q = dparent.get(q)
    return vis


def shown_pages(vis):
    # the pages a control is shown on: those its conditions name, without those named inside a negation ("![page N +
    # ...]": the button of the output of this video gives way there to the upscaler's on the Video page); none named,
    # any page
    return set(re.findall(PAGE, re.sub(r'!\[[^\]]*\]', '', ' '.join(vis))))


shown_on, on_tabs, runs, bad = set(), [], 0, []
for c in droot.iter('control'):
    for o in c.findall('onclick'):
        if (o.text or '').strip() != ACTION:
            continue
        runs += 1
        if c.get('type') == 'togglebutton' and o.get('condition') == CHOICE:
            on_tabs.append(c.get('id'))
            continue
        vis = visibles(c)
        if c.get('type') != 'button' or o.get('condition') is not None or \
                not any(v == CHOICE or v.startswith(CHOICE + ' + ') for v in vis):
            bad.append('control %s (%s)' % (c.get('id'), c.get('type')))
            continue
        shown_on |= shown_pages(vis) or {'any'}
if bad or not ('any' in shown_on or {'5555', '5556'} <= shown_on) or sorted(on_tabs) not in ([], ['5555', '5556']):
    fails.append('the output of this video is not reachable as it must be (buttons shown on %s, OK on tabs %s, '
                 'other controls that run it: %s)' % (sorted(shown_on), sorted(on_tabs), ', '.join(bad) or 'none'))
# the upscaler of the videos of this kind: PlayerControl(HadesUpscaler) runs from a button of the Video page (5557) shown
# where the property says which upscaler, and from OK on that tab; nothing else runs it
UACTION, UCHOICE = 'PlayerControl(HadesUpscaler)', '!String.IsEmpty(Window(Home).Property(hades.video.upscaler))'
ushown, utabs, ubad = set(), [], []
for c in droot.iter('control'):
    for o in c.findall('onclick'):
        if (o.text or '').strip() != UACTION:
            continue
        if c.get('type') == 'togglebutton' and o.get('condition') == UCHOICE:
            utabs.append(c.get('id'))
            continue
        vis = visibles(c)
        if c.get('type') != 'button' or o.get('condition') is not None or not any(UCHOICE in v for v in vis):
            ubad.append('control %s (%s)' % (c.get('id'), c.get('type')))
            continue
        ushown |= shown_pages(vis) or {'any'}
if ubad or ushown != {'5557'} or utabs != ['5557']:
    fails.append('the upscaler of the videos of this kind is not reachable as it must be (buttons shown on %s, OK on tabs '
                 '%s, other controls that run it: %s)' % (sorted(ushown), sorted(utabs), ', '.join(ubad) or 'none'))
# Kodi puts what a $VAR or an $INFO says in its place once, from the outside in: one inside of the words that go around another
# is shown as it is written ("(4K$VAR[..."). $LOCALIZE, $ADDON and $COMMA go in before, and may be there
def nested(xml):
    for m in re.finditer(r'\$(?:ESC)?(?:INFO|VAR)\[', xml):
        i, depth = m.end(), 1
        while depth and i < len(xml) and xml[i] != '\n':
            depth += {'[': 1, ']': -1}.get(xml[i], 0)
            i += 1
        if re.search(r'\$(?:ESC)?(?:INFO|VAR)\[', xml[m.end():i]):
            yield xml[m.start():i]


ESTUARY = ROOT + 'addons/skin.estuary/xml/'
for f in [H + 'DialogHadesPlayerInfo.xml', H + 'HadesIncludes.xml'] + [ESTUARY + f for f in ('DialogPlayerProcessInfo.xml', 'Variables.xml')]:
    for words in nested(open(f, encoding='utf-8').read()):
        fails.append('%s: a value inside of the words of another is shown as it is written: %s' % (os.path.basename(f), words[:160]))


# two texts of the same place, shown by the same conditions, are drawn one over the other ("not known" over the value that
# is known: its condition has to be the opposite one)
def when_of(c):
    return tuple(sorted((v.text or '').strip() for v in c.findall('visible')))


def boxes_of(c):
    """Where a label or a group is in its parent: a group that only has a condition, where each thing that it holds is."""
    try:
        x, y, w, h = (float(c.findtext(k)) for k in ('left', 'top', 'width', 'height'))
        return [(x, y, x + w, y + h)]
    except (TypeError, ValueError):
        if c.get('type') != 'group' or c.find('left') is not None or c.find('top') is not None:
            return []
        return [b for d in c.findall('control') if d.get('type') in ('label', 'group') for b in boxes_of(d)]


def meet(bs, es):
    return any(b[0] < e[2] and e[0] < b[2] and b[1] < e[3] and e[1] < b[3] for b in bs for e in es)


def over_another(xml):
    root = ET.fromstring(xml)
    for q in root.iter():
        if q.get('type') == 'grouplist':
            continue  # (one after the other)
        places = {}
        for c in q.findall('control'):
            if c.get('type') != 'label' or not (c.findtext('label') or '').strip():
                continue
            at = tuple((c.findtext(k) or '').strip() for k in ('left', 'top', 'right', 'bottom', 'align'))
            when = when_of(c)
            if (at, when) in places:
                yield places[at, when], c.findtext('label')
            places[at, when] = c.findtext('label')
        # and a text on a group of figures that is shown when it is: "not known" on the figures that are known
        boxes = [(c, boxes_of(c), when_of(c)) for c in q.findall('control') if c.get('type') in ('label', 'group')]
        for i, (c, bs, when) in enumerate(boxes):
            for d, es, other in boxes[i + 1:]:
                if when and when == other and c.get('type') != d.get('type') and meet(bs, es):
                    yield tuple(next((x.text for x in y.iter('label') if (x.text or '').strip()), '') for y in (c, d))


for f in (H + 'DialogHadesPlayerInfo.xml', ESTUARY + 'DialogPlayerProcessInfo.xml'):
    for one, other in over_another(open(f, encoding='utf-8').read()):
        fails.append('%s: drawn one over the other: %s and %s' % (os.path.basename(f), one[:100], other[:100]))
print('FAILED %d\n  ' % len(fails) + '\n  '.join(fails) if fails else 'generated pages: all checks passed (%d variables, %d maps)' % (len(defined), len(maps)))
sys.exit(1 if fails else 0)
