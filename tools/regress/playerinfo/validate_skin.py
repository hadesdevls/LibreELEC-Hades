# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# usage: validate_skin.py <Kodi tree> [<labels.txt> | --labels <file to write>]
# Checks of the skin files of the player information. Every check has its other direction in
# validate_skin_mutants.py (a broken copy must fail).
import os, re, sys
import xml.etree.ElementTree as ET

if len(sys.argv) < 2:
    sys.exit('usage: validate_skin.py <Kodi tree>')
ROOT = sys.argv[1]
if not ROOT.endswith('/'):
    ROOT += '/'
SKIN = ROOT + 'addons/skin.estuary/'
fails = []
notes = []


def fail(msg):
    fails.append(msg)


def parse(path):
    try:
        return ET.parse(path).getroot()
    except Exception as e:
        fail('not well-formed: %s: %s' % (path, e))
        return None


def po_ids(path):
    ids = {}
    cur = None
    for line in open(path, encoding='utf-8'):
        m = re.match(r'msgctxt "#(\d+)"', line)
        if m:
            cur = int(m.group(1))
        m = re.match(r'msgid "(.*)"', line)
        if m and cur is not None:
            ids[cur] = [m.group(1), None]
        m = re.match(r'msgstr "(.*)"', line)
        if m and cur is not None and cur in ids:
            ids[cur][1] = m.group(1)
            cur = None
    return ids


dialog = parse(SKIN + 'xml/DialogPlayerProcessInfo.xml')
includes = parse(SKIN + 'xml/Includes_HadesPlayerInfo.xml')
variables = parse(SKIN + 'xml/Variables.xml')
maps = parse(SKIN + 'xml/Includes_Maps.xml')
if None in (dialog, includes, variables):
    print('\n'.join(fails))
    sys.exit(1)
for lang in ('en_gb', 'es_es', 'es_ar', 'es_mx'):
    pass

# ---- text of the files of the player information
def alltext(e):
    return ' '.join([x.text or '' for x in e.iter()] + [v for x in e.iter() for v in x.attrib.values()])


own_vars = {}
for v in variables.iter('variable'):
    own_vars[v.get('name')] = v
all_var_names = set(own_vars)
texts = alltext(dialog) + ' ' + alltext(includes)
for name in [n for n in own_vars if n.startswith('Hades')]:
    texts += ' ' + alltext(own_vars[name])

# 1. every string id resolves (Estuary's, or Kodi's own)
estuary = po_ids(SKIN + 'language/resource.language.en_gb/strings.po')
core = po_ids(ROOT + 'addons/resource.language.en_gb/resources/strings.po')
used = set(int(n) for n in re.findall(r'\$LOCALIZE\[(\d+)\]', texts))
# Kodi reads $LOCALIZE[n] as a string of the skin only for 31000 to 31999 (ADDON::IsSkinStringId): above that it is a
# string of Kodi itself, and an id of Estuary's there comes out blank (or as someone else's text). Estuary's own
# strings from 32000 are read as $ADDON[skin.estuary n].
used |= set(int(n) for n in re.findall(r'\$ADDON\[skin\.estuary (\d+)\]', texts))
for n in sorted(set(int(n) for n in re.findall(r'\$LOCALIZE\[(\d+)\]', texts))):
    if n in estuary and not 31000 <= n <= 31999:
        fail('$LOCALIZE[%d] is a string of Estuary outside 31000-31999: Kodi does not read it so; use $ADDON[skin.estuary %d]' % (n, n))
for n in sorted(set(int(n) for n in re.findall(r'\$ADDON\[skin\.estuary (\d+)\]', texts))):
    if n not in estuary:
        fail('$ADDON[skin.estuary %d] is not a string of Estuary' % n)
for n in sorted(used):
    if n not in estuary and n not in core:
        fail('$LOCALIZE[%d] is in neither Estuary\'s strings nor Kodi\'s' % n)
# the ids of the player information: in the four languages, translated in the three Spanish ones, English as the id
mine = sorted(n for n in estuary if 52700 <= n <= 52899)
for lang in ('es_es', 'es_ar', 'es_mx'):
    es = po_ids(SKIN + 'language/resource.language.%s/strings.po' % lang)
    for n in mine:
        if n not in es:
            fail('%s lacks #%d' % (lang, n))
        elif not es[n][1]:
            fail('%s: #%d has no translation' % (lang, n))
        elif es[n][0] != estuary[n][0]:
            fail('%s: #%d has another msgid than en_gb' % (lang, n))
for n in mine:
    if n not in used:
        fail('#%d is written and used by no skin file' % n)
    if estuary[n][1] != '':
        fail('en_gb #%d has a msgstr (English is the msgid)' % n)
for lang in ('es_ar', 'es_mx'):
    es = po_ids(SKIN + 'language/resource.language.%s/strings.po' % lang)
    for n in mine:
        if n in es and 'vídeo' in (es[n][1] or ''):
            fail('%s #%d writes vídeo' % (lang, n))

# 2. every $VAR resolves
for name in sorted(set(re.findall(r'\$(?:ESC)?VAR\[\s*([A-Za-z0-9_]+)', texts + ' ' + ' '.join(alltext(own_vars[n]) for n in own_vars if n.startswith('Hades'))))):
    if name not in all_var_names:
        fail('$VAR[%s] is not a variable of Estuary' % name)
# maps used
map_names = set(m.get('name') for m in maps.iter('map')) if maps is not None else set()
for name in sorted(set(re.findall(r'\$MAP\[\s*([A-Za-z0-9_]+)', texts))):
    if name not in map_names:
        fail('$MAP[%s] is not a map of Estuary' % name)

# 3. includes: every call names a definition, and gives what it needs
defs = {i.get('name'): i for i in includes.iter('include') if i.get('name')}
for c in dialog.iter('include'):
    name = c.get('content')
    if name is None:
        continue
    if name not in defs:
        fail('include %s is not defined' % name)
        continue
    d = defs[name]
    given = {p.get('name') for p in c.findall('param')}
    declared = {p.get('name') for p in d.findall('param')}
    for g in given:
        if g not in declared:
            fail('include %s: parameter %s is not one of its own' % (name, g))
    for p in d.findall('param'):
        pass
    body = alltext(d.find('definition'))
    for u in set(re.findall(r'\$PARAM\[(\w+)\]', body)):
        if u not in declared:
            fail('include %s uses $PARAM[%s] that it does not declare' % (name, u))
# a "flash" parameter names a key that the window system publishes and lights
cpp = open(ROOT + 'xbmc/windowing/gbm/WinSystemGbmGLESContext.cpp', encoding='utf-8').read()
cpp_all = cpp + open(ROOT + 'xbmc/windowing/gbm/WinSystemGbm.cpp', encoding='utf-8').read()
# (1.3: and the page the dialog opens on, hades.info.open, by the dialog; the brightness of a whole Dolby Vision
# film, hades.l1graph*, by its reader)
# (3.0: what arrives and what has happened, hades.conn.* and hades.ev.*, by what watches the playback; the report of it,
# hades.share.*, by what writes it)
# (3.1: whether the graphics card draws the room of the speakers, hades.room, by its control; what the engine does now and why,
# hades.now.*, by its text; what the card over the end of an episode offers, that the subtitles go above, hades.next.*, by its window)
for f in ('xbmc/dialogs/GUIDialogPlayerProcessInfo.cpp', 'xbmc/cores/VideoPlayer/DVDDemuxers/DoviL1Graph.cpp',
          'xbmc/utils/PlaybackWatch.cpp', 'xbmc/dialogs/HadesPanelActions.cpp', 'xbmc/guilib/GUIHadesRoomControl.cpp',
          'xbmc/utils/EngineNowText.cpp', 'xbmc/dialogs/GUIDialogHadesNext.cpp'):
    cpp_all += open(ROOT + f, encoding='utf-8').read()
prefixes = re.search(r'static const char\* const prefixes\[\] = \{(.*?)\};', cpp, re.S).group(1)
prefixes = re.findall(r'"([^"]+)"', prefixes)
for c in dialog.iter('include'):
    for p in c.findall('param'):
        if p.get('name') == 'flash':
            key = 'hades.' + p.get('value')
            if '"%s"' % key not in cpp:
                fail('flash key %s is not published by the window system' % key)
            if not any(key.startswith(pre) for pre in prefixes) or key in ('hades.dv.l1changes', 'hades.audio.bitrate', 'hades.video.bitrate'):
                fail('flash key %s is not one that the window system lights' % key)

# 4. every property that the skin reads is published
props = set(re.findall(r'Property\((hades\.[A-Za-z0-9_.]+)\)', texts))
for pr in sorted(props):
    if '"%s"' % pr not in cpp_all and pr not in ('hades.f.',):
        # the flash properties are made of a key: hades.f.<key>
        if pr.startswith('hades.f.'):
            continue
        fail('property %s is read by the skin and published by no one' % pr)

# 5. control ids: no duplicates
ids = [c.get('id') for c in dialog.iter('control') if c.get('id')]
dup = {i for i in ids if ids.count(i) > 1}
if dup:
    fail('duplicate control ids: %s' % sorted(dup))
# the tabs and their pages: each tab sets a page that a page group shows (a tab is a button, or a togglebutton, which
# alone draws its alternative texture for the page shown: GUIControlFactory.cpp, usealttexture)
tabs = {c.get('id'): c for c in dialog.iter('control') if c.get('type') in ('button', 'togglebutton') and c.get('id', '').startswith('55')}
pages = set(re.findall(r'PlayerInfoDialogFocus\),(\d+)\)</visible>', open(SKIN + 'xml/DialogPlayerProcessInfo.xml', encoding='utf-8').read()))
for tid in ('5556', '5551', '5557', '5555', '5558', '5559', '5554'):
    if tid not in tabs:
        fail('no tab %s' % tid)
    if tid not in pages:
        fail('no page for tab %s' % tid)
for p in pages:
    if p not in tabs and p not in ('5560', '5561', '5562', '5563', '5564', '5565'):
        fail('page %s has no tab' % p)
for tid, c in tabs.items():
    if tid in ('5560', '5561', '5562', '5563', '5564', '5565'):
        continue
    if 'SetProperty(PlayerInfoDialogFocus,%s,Home)' % tid not in alltext(c):
        fail('tab %s does not set its page' % tid)

# 6. the labels that the panel showed: nothing of them is gone (a label or a Player.Process); the reference is a file
# of them, one a line, given as the second argument ("--labels <file>" writes those of this tree there instead)
WRITE = sys.argv[3] if len(sys.argv) > 3 and sys.argv[2] == '--labels' else None
old = open(sys.argv[2], encoding='utf-8').read() if len(sys.argv) > 2 and not WRITE else ''
old_labels = set(re.findall(r'(?:Player\.Process\([a-z.]+\)|VideoPlayer\.[A-Za-z]+|PVR\.[A-Za-z]+|System\.[A-Za-z]+(?:\([a-z.]+\))?|Player\.CacheLevel|hades\.[a-z0-9.]+)', old))
new_labels = set(re.findall(r'(?:Player\.Process\([a-z.]+\)|VideoPlayer\.[A-Za-z]+|PVR\.[A-Za-z]+|System\.[A-Za-z]+(?:\([a-z.]+\))?|Player\.CacheLevel|hades\.[a-z0-9.]+)', texts))
ignored = {'System.Memory(used.percent)', 'System.SupportsCPUUsage', 'System.CpuUsage', 'hades.sys.memory'}
# the same thing from the same place, written another way
equivalent = {
    'Player.Process(videowidth)': 'hades.video.size',   # the width and the height of the cache, together
    'Player.Process(videoheight)': 'hades.video.size',
    'VideoPlayer.SubtitleCodec': '$VAR[SubtitleCodecVar',  # which maps that label
    'hades.dv.compose': 'hades.dv.composebits',  # the composer, said in two rows: its bits and its maps
    # the source's audio: the same values of the data cache (GetAudioBitsPerSample(), GetAudioSampleRate()), the rate
    # in kHz
    'Player.Process(audiobitspersample)': 'hades.audio.srcbits',
    'Player.Process(audiosamplerate)': 'hades.audio.srcrate',
    # ALLM, QMS and FreeSync of the TV, on one row since this version (those declared)
    'hades.tv.allm': 'hades.tv.features',
    'hades.tv.qms': 'hades.tv.features',
    'hades.tv.freesync': 'hades.tv.features',
    # HDR10+ of the pictures of a stream that says HDR10: Kodi's own label has it since 3.1
    'hades.src.hdrtype': 'VideoPlayer.HdrType',
}
for old_label, new_text in equivalent.items():
    if old_label in old_labels and new_text in texts:
        ignored.add(old_label)
gone = sorted(l for l in old_labels - new_labels if l not in ignored)
for l in gone:
    fail('the panel showed %s (the reference of its labels) and does not' % l)
notes.append('labels of the reference: %d, of the panel: %d' % (len(old_labels), len(new_labels)))
if WRITE:
    open(WRITE, 'w', encoding='utf-8').write(''.join(l + '\n' for l in sorted(new_labels)))

# 7. what the panel says of the output in native Dolby Vision Low-Latency, which Hades maps to the display: no text of
# the variables that its pages show says "TV-led" (issue #25: the Output row said "Native, TV-led"); and, the other
# direction (the evaluation below sees the condition), in Standard the Output row says it. The conditions are evaluated
# for the properties of the state below (String.IsEqual, String.IsEmpty, !, +, |, [ ]; anything else is false). The
# display's own capability (hades.dv.display: "Dolby Vision Standard (TV-led)" where it takes Standard) is not a
# property of the state: it says what the display takes, not what it is sent.
EN = {n: v[0] for n, v in estuary.items()}
TV_LED = 'TV-led'
ATOM = r'[A-Za-z][A-Za-z0-9_.]*(?:\((?:[^()]|\([^()]*\))*\))?'


def cond_true(cond, state):
    toks = re.findall(r'[!+|\[\]]|' + ATOM, cond)
    pos = [0]

    def atom(t):
        m = re.match(r'String\.IsEqual\((.*),([^,]*)\)$', t)
        if m:
            return state.get(m.group(1).strip(), '').lower() == m.group(2).strip().lower()
        m = re.match(r'String\.IsEmpty\((.*)\)$', t)
        if m:
            return state.get(m.group(1).strip(), '') == ''
        # (a boolean of the state, such as Player.HasVideo)
        return state.get(t) is True

    def unary():
        t = toks[pos[0]]
        pos[0] += 1
        if t == '!':
            return not unary()
        if t == '[':
            v = disj()
            pos[0] += 1  # the ']'
            return v
        return atom(t)

    def conj():
        v = unary()
        while pos[0] < len(toks) and toks[pos[0]] == '+':
            pos[0] += 1
            v = unary() and v
        return v

    def disj():
        v = conj()
        while pos[0] < len(toks) and toks[pos[0]] == '|':
            pos[0] += 1
            v = conj() or v
        return v

    return disj()


def var_text(defs, name, state, depth=0):
    v = defs.get(name)
    if v is None or depth > 8:
        return ''
    for value in v.findall('value'):
        c = value.get('condition')
        if c is None or cond_true(c, state):
            t = value.text or ''
            t = re.sub(r'\$ADDON\[skin\.estuary (\d+)\]', lambda m: EN.get(int(m.group(1)), ''), t)
            t = re.sub(r'\$VAR\[([A-Za-z0-9_]+)\]', lambda m: var_text(defs, m.group(1), state, depth + 1), t)
            return re.sub(r'\$INFO\[[^\]]*\]', '', t)
    return ''


def used_vars(defs, text):
    seen, todo = set(), set(re.findall(r'\$(?:ESC)?VAR\[\s*([A-Za-z0-9_]+)', text))
    while todo:
        n = todo.pop()
        if n in seen or n not in defs:
            continue
        seen.add(n)
        todo |= set(re.findall(r'\$(?:ESC)?VAR\[\s*([A-Za-z0-9_]+)', alltext(defs[n])))
    return seen


def dv_state(transport):
    p = 'Window(Home).Property(%s)'
    return {p % 'hades.dv.state': 'native', p % 'hades.dv.transport': transport, p % 'hades.out.signal': 'dv',
            'VideoPlayer.HdrType': 'dolbyvision'}


def check_low_latency(where, defs, shown_text):
    shown = used_vars(defs, shown_text)
    ll = dv_state('lowlatency')
    for n in sorted(n for n in shown if TV_LED in var_text(defs, n, ll)):
        fail('%s: in native Dolby Vision Low-Latency $VAR[%s] says "%s"' % (where, n, var_text(defs, n, ll)))
    std = var_text(defs, 'HadesOvDVOutVar', dv_state('source'))
    if TV_LED not in std:
        fail('%s: in native Dolby Vision Standard $VAR[HadesOvDVOutVar] does not say %s (%r): the check of '
             'Low-Latency sees nothing' % (where, TV_LED, std))
    return len(shown)


n_ll = check_low_latency('Estuary', own_vars, texts)
notes.append('Low-Latency: %d variables that the panel shows, none says %s' % (n_ll, TV_LED))
# ... and the same of the pages made for every skin (system/hades), where the tree has them
gen_inc, gen_dlg = ROOT + 'system/hades/HadesIncludes.xml', ROOT + 'system/hades/DialogHadesPlayerInfo.xml'
if os.path.exists(gen_inc) and os.path.exists(gen_dlg):
    g_inc, g_dlg = parse(gen_inc), parse(gen_dlg)
    if g_inc is not None and g_dlg is not None:
        g_defs = {v.get('name'): v for v in g_inc.iter('variable')}
        n_ll = check_low_latency('system/hades', g_defs, alltext(g_dlg) + ' ' + alltext(g_inc))
        notes.append('Low-Latency in system/hades: %d variables that its pages show, none says %s' % (n_ll, TV_LED))

# 8. the bitrates of now, in Estuary's panel and in the pages made for every skin. With music, the row Live bitrate
# (#51676) of the page of the sound has the audio part alone (issue #53: it said "Video 0.0 Mb/s", as
# Player.Process(videolivebitrate) is never empty there). With a video that row is not shown, and each bitrate has a row
# of its own (#51812) on its page: hades.video.bitrate on the one of the video, hades.audio.bitrate on that of the sound
VB, AB = 'Player.Process(videolivebitrate)', 'Player.Process(audiolivebitrate)'
RATE_STATES = (('music', {'Player.HasVideo': False, VB: '0.0 Mb/s', AB: '82 Kb/s'}, False),
               ('a video', {'Player.HasVideo': True, VB: '24.1 Mb/s', AB: '640 Kb/s'}, True))
RATES = (('5557', 'hades.video.bitrate'), ('5558', 'hades.audio.bitrate'))
PAGE_OF = {'Estuary': 'PlayerInfoDialogFocus', 'system/hades': 'HadesPlayerInfoPage'}


def expand(defs, text, state, depth=0):
    """text with each $VAR the value its conditions give in state; the $INFO kept"""
    def one(m):
        v = defs.get(m.group(1))
        if v is None or depth > 8:
            return ''
        for value in v.findall('value'):
            c = value.get('condition')
            if c is None or cond_true(c, state):
                return expand(defs, value.text or '', state, depth + 1)
        return ''
    return re.sub(r'\$VAR\[([A-Za-z0-9_]+)\]', one, text)


# A recognized block version can still have an interface that Kodi cannot
# interpret. Check both views and keep the output button reachable (#73).
def check_unknown_interface(where, variables, root):
    state = {'Window(Home).Property(hades.tv.dv)': 'unread',
             'Window(Home).Property(hades.tv.dvversion)': '4',
             'Window(Home).Property(hades.dv.reason)': 'unread',
             'VideoPlayer.HdrType': 'dolbyvision'}
    label = '$ADDON[skin.estuary 61922]'
    if expand(variables, '$VAR[HadesDVReasonVar]', state) != label:
        fail(where + ' assigns a mode to an unrecognized interface')
    if expand(variables, '$VAR[HadesTvDvVar]', state) != label + '$INFO[Window(Home).Property(hades.tv.dvversion), (v,)]':
        fail(where + ' omits the declaration or its block version')
    button = root.find(".//control[@id='5555']")
    condition = button.findtext('visible') if button is not None else None
    if not condition or not cond_true(condition, state):
        fail(where + ' hides the output button for an unrecognized interface')
    state['VideoPlayer.HdrType'] = 'hdr10'
    if condition and cond_true(condition, state):
        fail(where + ' shows the Dolby Vision button for unrelated video')


check_unknown_interface('Estuary', own_vars, dialog)
if os.path.exists(gen_inc) and os.path.exists(gen_dlg) and g_inc is not None and g_dlg is not None:
    check_unknown_interface('system/hades', g_defs, g_dlg)
notes.append('Unrecognized Dolby Vision interface: reason, version and output button')


# The RPU can say no residual is needed. That is different from a FEL
# picture drawn without its residual. The property alone does not say why.
def check_layers(where, defs, page):
    if '$VAR[HadesDVLayersShortVar]' not in alltext(page):
        fail(where + ' does not show the layer status')
    for layers, expected in (('BL', 'BL'), ('MEL', 'BL (MEL, EL not needed)'), ('FEL', 'BL + EL (FEL)'),
                             ('MELSKIP', 'BL (MEL, EL not needed)'),
                             ('FELGAP', 'BL (FEL, EL omitted)'), ('', ''), ('unknown', '')):
        state = {'Window(Home).Property(hades.dv.layers)': layers}
        for name in ('HadesDVLayersVar', 'HadesDVLayersShortVar'):
            actual = var_text(defs, name, state)
            if actual != expected:
                fail('%s %s for %r: got %r, expected %r' % (where, name, layers, actual, expected))
    state = {'Window(Home).Property(hades.sum.code)': 'fel_resync'}
    if var_text(defs, 'HadesSumSubVar', state) != (
            'This frame shows the base picture without the extra detail from FEL.'):
        fail(where + ' does not explain the missing FEL detail')
    # (a file converted without its layer is not a frame that waits for it)
    if var_text(defs, 'HadesSumSubVar', {'Window(Home).Property(hades.sum.code)': 'fel_gone'}) != '$LOCALIZE[67563]':
        fail(where + ' does not explain a file without its FEL layer')


check_layers('Estuary', own_vars, dialog)
if os.path.exists(gen_inc) and os.path.exists(gen_dlg) and g_inc is not None and g_dlg is not None:
    check_layers('system/hades', g_defs, g_dlg)
notes.append('Dolby Vision layers: BL, MEL, FEL, skipped MEL, missing FEL detail, empty and unknown')


# The panel opens over any window while something plays (Home, a list): a text that asks what a list has in focus, or that has
# a value over the full screen video alone, tells the codec of another film there, or none.
def check_player_only(where, defs, shown_text):
    shown = used_vars(defs, shown_text)
    for n in sorted(shown):
        text = ET.tostring(defs[n], encoding='unicode')
        for bad in ('ListItem.', 'Window.IsActive(fullscreenvideo)', 'Window.IsActive(visualisation)'):
            if bad in text:
                fail('%s: $VAR[%s] asks %s, and the panel can be over another window' % (where, n, bad))
    # (a line whose first fact is not known does not begin with the comma of the second)
    line = next(((v.text or '') for v in defs['HadesOvFilmLineVar'].findall('value')
                 if v.get('condition') is None or cond_true(v.get('condition'), {})), '')
    if 'hades.video.bitrate' not in line or '$COMMA' in line:
        fail('%s: the line of the film without its codec begins with a comma: %r' % (where, line))
    return len(shown)


n_po = check_player_only('Estuary', own_vars, texts)
if os.path.exists(gen_inc) and os.path.exists(gen_dlg) and g_inc is not None and g_dlg is not None:
    check_player_only('system/hades', g_defs, alltext(g_dlg) + ' ' + alltext(g_inc))
# (the skin of Hades has those pages with variables of its own, and what it does not have is that of system/hades)
hades_skin = os.environ.get('HADES_SKIN_VARIABLES') or os.path.join(
    os.path.dirname(os.path.abspath(__file__)), '../../../packages/mediacenter/kodi-theme-Hades/overlay/xml/Variables.xml')
h_root = parse(hades_skin)
h_vars = {} if h_root is None else {v.get('name'): v for v in h_root.iter('variable')}
if len(h_vars) < 100:
    fail('the skin of Hades has %d variables: this looks at the wrong file' % len(h_vars))
else:
    check_player_only('the skin of Hades', {**own_vars, **h_vars}, texts)
notes.append('Over any window: %d variables that the panel shows, all of what plays' % n_po)


def check_bitrate(where, defs, visible, value):
    if visible is None or value is None:
        fail('%s: no row of #51676 (Live bitrate) with a value and a condition' % where)
        return
    for label, state, video in RATE_STATES:
        shown, text = cond_true(visible, state), expand(defs, value, state)
        if video:
            if shown:
                fail('%s: the row Live bitrate is shown with a video, whose rates have rows of their own' % where)
        elif not shown or VB in text or AB not in text:
            fail('%s: the row Live bitrate with %s: %s, the video part %s, the audio part %s (must be shown, not there '
                 'and there)' % (where, label, 'shown' if shown else 'not shown', 'there' if VB in text else 'not there',
                                'there' if AB in text else 'not there'))


def check_own_rates(where, root, element, words):
    """Each rate of a video in the row of its page: the text of the row says it, and it shows while there is one"""
    for pid, prop in RATES:
        page = next((c for c in root.iter('control') if c.get('type') == 'group' and any(
            (v.text or '').strip() == 'String.IsEqual(Window(Home).Property(%s),%s)' % (PAGE_OF[where], pid)
            for v in c.findall('visible'))), None)
        rows = [e for e in (page.iter(element) if page is not None else ()) if words(e) and
                '$ADDON[skin.estuary 51812]' in words(e)[0] and 'Property(%s)' % prop in words(e)[0]]
        state = {'Window(Home).Property(%s)' % prop: '24.1', 'VideoPlayer.AudioCodec': 'eac3', 'Player.HasVideo': True}
        if not any(cond_true(words(e)[1], state) for e in rows):
            fail('%s: page %s does not show %s in a row of its own' % (where, pid, prop))


row = [e for e in dialog.iter('include') if e.get('content', '').startswith('HadesPanelRow') and
       any(p.get('name') == 'name' and p.get('value') == '$ADDON[skin.estuary 51676]' for p in e.findall('param'))]
params = {p.get('name'): p.get('value') for p in row[0].findall('param')} if len(row) == 1 else {}
check_bitrate('Estuary', own_vars, params.get('visible'), params.get('value'))


def row_words(e):
    if not e.get('content', '').startswith('HadesPanelRow'):
        return None
    p = {q.get('name'): q.get('value') or '' for q in e.findall('param')}
    return ' '.join(p.values()), p.get('visible')


def group_words(e):
    if e.get('type') not in ('group', 'grouplist') or e.find('visible') is None or len(list(e.iter('control'))) > 6:
        return None
    return ' '.join(lab.text or '' for lab in e.iter('label')), e.find('visible').text


check_own_rates('Estuary', dialog, 'include', row_words)
if os.path.exists(gen_inc) and os.path.exists(gen_dlg) and g_inc is not None and g_dlg is not None:
    groups = [e for e in g_dlg.iter() if e.find('visible') is not None and
              any(lab.text == '$ADDON[skin.estuary 51676]' for lab in e.iter('label'))]
    g = min(groups, key=lambda e: sum(1 for _ in e.iter()), default=None)
    box = g.find('.//control[@type="textbox"]/label') if g is not None else None
    check_bitrate('system/hades', g_defs, g.find('visible').text if g is not None else None,
                  box.text if box is not None else None)
    check_own_rates('system/hades', g_dlg, 'control', group_words)
notes.append('Live bitrate: with music alone; with a video each rate in the row of its page, in Estuary and in system/hades')

print('\n'.join('note: ' + n for n in notes))
if fails:
    print('FAILED %d' % len(fails))
    print('\n'.join('  ' + f for f in fails))
    sys.exit(1)
print('skin checks: all passed (%d string ids of the player information, %d variables, %d includes, %d property reads)' % (len(mine), len(own_vars), len(defs), len(props)))
