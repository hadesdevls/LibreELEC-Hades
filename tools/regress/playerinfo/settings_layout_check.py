#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# The layout of the settings of a Kodi tree (system/settings/settings.xml), as LibreELEC Hades lays them out by what goes
# out (docs/settings.md, "How the settings are laid out"):
#  - every setting id of 1.1 (ref/settings-ids-1.1.txt) is still there, and no id twice: Kodi keeps a value by its id,
#    so a value that a user set survives a move, and 1.1 reads the same guisettings.xml (the migration both ways);
#  - the categories of Hades for the picture right after System > Display, in their order and with their headings
#    (1.3: Dolby Vision, HDR, Projector, Picture calibration);
#  - the groups of System > Display, of those four, of Player > Videos, Player > Subtitles and System > Audio in their
#    order, each
#    setting named below in its group and in that order (other settings may sit between them), at its level;
#  - a setting with a parent comes after it, in its category; every setting that a dependency or a parent names exists;
#  - every setting that an override file of the build names (LibreELEC's appliance*.xml, Kodi's system/settings/linux.xml)
#    is in the section, category and group that the file names, which is where Kodi looks for it;
#  - the heading and help strings of the layout are in the core strings, mirrored in Estuary's en_gb, translated in
#    es_es, es_ar and es_mx, and mapped to Estuary by GUIDialogSettingsBase::GetLocalizedString();
#  - and so is every string of Hades (59000 to 65999; 1.3 added 63700 and up, 2.0 64000 and up) that a settings file
#    of the tree uses as a label, a help, the label of an option or a format: a string without that mapping is shown
#    in English in Spanish, as GetLocalizedString() takes it from the core strings alone (the options of the
#    upscalers 62082 and 62083, 1.2). Core audio and bitmap controls use the installed language overlay,
#    checked here in every language;
#  - every setting of Hades in a settings file is in one of the two lists of "Reset LibreELEC Hades settings"
#    (HADES_RESET, HADES_RESET_KEPT in xbmc/settings/DisplaySettings.cpp), and in only one: a setting in neither
#    keeps its value through the reset without a reason written down;
#  - every setting of Hades that is a button is among the ones that somebody listens to (RegisterCallback()): one that
#    is not is drawn, and does nothing when it is pressed.
# usage: settings_layout_check.py <Kodi tree> <ids of 1.1> [<override file>...]
import pathlib
import re
import sys
import xml.etree.ElementTree as ET

tree = pathlib.Path(sys.argv[1])
ids11 = [l.strip() for l in open(sys.argv[2], encoding='utf-8') if l.strip() and not l.startswith('#')]
overrides = [pathlib.Path(p) for p in sys.argv[3:]]
fails = 0


def check(ok, what):
    global fails
    fails += not ok
    print(('ok   ' if ok else 'FAIL ') + what)


root = ET.parse(tree / 'system/settings/settings.xml').getroot()
where = {}        # id -> (section, category, group, index in the group, level, parent)
groups = {}       # (section, category) -> [(group id, label)]
order = {}        # (section, category, group) -> [ids]
dup = []
for sec in root.findall('section'):
    for cat in sec.findall('category'):
        key = (sec.get('id'), cat.get('id'))
        groups[key] = []
        for grp in cat.findall('group'):
            groups[key].append((grp.get('id'), grp.get('label')))
            ids = order.setdefault(key + (grp.get('id'),), [])
            for s in grp.findall('setting'):
                sid = s.get('id')
                if sid in where:
                    dup.append(sid)
                lvl = s.findtext('level')
                where[sid] = key + (grp.get('id'), len(ids), int(lvl) if lvl else None, s.get('parent'))
                ids.append(sid)
check(not dup, f'no setting id twice ({len(where)} settings){": " + ", ".join(dup) if dup else ""}')
# (Kodi hides a group by its <requirement> alone, and reads nothing else that is written there: the light bar of 3.1)
odd = [f"{sec.get('id')}/{cat.get('id')}/{grp.get('id')} <{x.tag}>" for sec in root.findall('section') for cat in sec.findall('category')
       for grp in cat.findall('group') for x in grp if x.tag not in ('setting', 'requirement', 'control')]
check(not odd, f'every group has only what Kodi reads in a group{": " + ", ".join(odd) if odd else ""}')
gone = [i for i in ids11 if i not in where]
check(not gone, f'every setting id of 1.1 is still there ({len(ids11)}){": gone " + ", ".join(gone[:8]) if gone else ""}')

# the layout: (section, category): [(group id, label, [(setting, level)...])...] in the order of the groups
L = {
    ('system', 'display'): [
        ('1', '16000', [('videoscreen.monitor', 0), ('videoscreen.screen', 0), ('videoscreen.resolution', 0),
                        ('videoscreen.screenmode', 0), ('videoscreen.hadeshdmivrr', 3), ('videoscreen.hadesvrrvideomode', 3),
                        ('videoscreen.hadesamdhdr10plusvrr', 3),
                        ('videoscreen.hadescontenttype', 3)]),
        ('3', '14126', [('videoscreen.whitelist', 3), ('videoscreen.hadeswholemultiple', 3)]),
        ('4', '14232', [('videoscreen.stereoscopicmode', 2), ('videoscreen.hades3doutput', 3),
                         ('videoscreen.hades3dlines', 4)]),
        ('5', '496', [('videoscreen.guicalibration', 3)]),
        # (1.3: the reset of the settings of Hades ends Display)
        # (3.1) the light on the front of the PC, a Steam Machine's
        ('14', '66054', [('videoscreen.hadeslightbar', 0), ('videoscreen.hadeslightbarlevel', 0)]),
        ('13', '63710', [('videoscreen.hadesreset', 1)]),
    ],
    # (1.3: the groups of Hades for the picture in categories of their own, each with the settings and the order it had
    # in Display)
    ('system', 'dolbyvision'): [
        ('1', '61104', [('videoscreen.hadesdvnative', 2), ('videoscreen.hadesdvmenus', 2), ('videoplayer.hadesbrightnessgraph', 1),
                        ('videoscreen.hadesdvlowlatency', 2),
                        ('videoscreen.hadesdvllalways', 3), ('videoscreen.hadesdvllblackedid', 3),
                        ('videoscreen.hadesdvllmanual', 3), ('videoscreen.hadesdvllpeak', 3), ('videoscreen.hadesdvllgamut', 3),
                        ('videoscreen.hadesdvllblack', 3), ('videoscreen.hadesdvhdmi14b', 2),
                        ('videoscreen.hadesdvconverter', 3), ('videoscreen.hadesdvdce', 2), ('videoscreen.hadesdvnotrims', 3),
                        # (2.0: the trim pass by output, for an HDR display and for SDR)
                        ('videoscreen.hadesdvtrimpasshdr', 3), ('videoscreen.hadesdvtrimpass', 3),
                        # (3.1: a trim made from those of other displays)
                        ('videoscreen.hadesdvtrimbetween', 3), ('videoscreen.hadesdvcm40', 3),
                        ('videoscreen.hadesdvcm40manual', 3), ('videoscreen.hadesdvcm40peak', 3),
                        # (3.0: a peak copied from one of these settings to another)
                        ('videoscreen.hadespeakcopy', 3)]),
        # (1.2.3: "Play HDR10+ videos as Dolby Vision" of three values; its boolean of before stays, hidden)
        ('2', '62500', [('videoscreen.hadesdvfromhdr10plusmode', 2), ('videoscreen.hadesdvfromhdr10', 2),
                         ('videoscreen.hadeshlgasdv', 2), ('videoscreen.hadesdualhdr', 3)]),
        ('3', '61106', [('videoscreen.hadesdvashdr10', 2), ('videoscreen.hadesdvashdr10fel', 3),
                        ('videoscreen.hadesdvashdr10plus', 3), ('videoscreen.hadesdvhdr10map', 3),
                        ('videoscreen.hadesdvhdr10peak', 3), ('videoscreen.hadesdvhdr10gamut', 3),
                        ('videoscreen.hadesdvhdr10curve', 3), ('videoscreen.hadesdvhdr10black', 3)]),
        ('4', '59964', [('videoscreen.hadesdvpathmode', 3), ('videoscreen.hadesdvtransport', 3), ('videoscreen.hadesdvgamutfine', 3)]),
        # (2.0: the picture profiles, settings/HadesProfiles.h: the switch, its editor, and the profiles as their text,
        # out of sight)
        ('5', '60570', [('videoscreen.hadesprofiles', 3), ('videoscreen.hadesprofilesedit', 3),
                        ('videoscreen.hadesprofilestext', 4)]),
    ],
    ('system', 'hdr'): [
        # (2.0: in groups of their own: HDR, HDR10 and HDR10+ adapted to the display (from Dolby Vision), SDR output,
        # menus and subtitles in HDR)
        ('1', '39191', [('winsystem.ishdrdisplay', 2), ('videoscreen.hadeshdrassdr', 2)]),
        ('5', '64553', [('videoscreen.hadeshdr10adapt', 3), ('videoscreen.hadeshdr10scenes', 3),
                        ('videoscreen.hadeshdr10limiton', 3), ('videoscreen.hadeshdr10limit', 3)]),
        ('3', '64551', [('videoscreen.hadesdvsdrtarget', 2), ('videoscreen.hadesdvsdrwhite', 3),
                        ('videoscreen.hadesdvsdrgamma', 3), ('videoscreen.hadesdvsdrcurve', 3),
                        ('videoscreen.hadessdrhdrgamut', 3),
                        ('videoscreen.hadessdrgamut', 3), ('videoscreen.hadessdrbt2020', 2)]),
        ('4', '64552', [('videoscreen.hadesguiwhite', 2), ('videoscreen.hadesguicurve', 3)]),
        ('2', '61105', [('videoscreen.hadeshdr10tunnel', 2), ('videoscreen.hadeshdr10tunnelall', 3),
                        ('videoscreen.hadeshdrrgb12', 3), ('videoscreen.hadeshdr420', 3), ('videoscreen.hadescolorformat', 3),
                        ('videoscreen.hadesmaxbpc', 3), ('videoscreen.hadesfloatoutput', 3), ('videoscreen.hadeshdrdepth', 3),
                        ('videoscreen.hadeshdrmorebits', 3), ('videoscreen.hadeshdrdeepcolour', 3), ('videoscreen.hadeshdrgmp', 2),
                        ('videoscreen.hadeshdrgmpasked', 4)]),
    ],
    ('system', 'television'): [
        # (3.1: a television over the home network: network/TvControl.h; what is there only for some makes has its make)
        ('1', '67700', [('videoscreen.hadestv', 1), ('videoscreen.hadestvbrand', 4), ('videoscreen.hadestvcontrols', 1), ('videoscreen.hadestvcode', 1)]),
        ('2', '66407', [('videoscreen.hadestvmodesdr', 1), ('videoscreen.hadestvmodehdr', 1), ('videoscreen.hadestvmodedv', 1),
                        ('videoscreen.hadestvlightsdr', 1), ('videoscreen.hadestvlighthdr', 1), ('videoscreen.hadestvlightdv', 1)]),
        ('3', None, [('videoscreen.hadestvpoweron', 1), ('videoscreen.hadestvpoweroff', 1), ('videoscreen.hadestvtoinput', 1),
                     ('videoscreen.hadestvinput', 2), ('videoscreen.hadestvvolume', 1)]),
    ],
    ('system', 'projector'): [
        # (the network control of a projector, up to 1.2.3 a group of Display after the HDR of projectors: network/ProjectorControl.h)
        ('1', '62700', [('videoscreen.hadesprojector', 2), ('videoscreen.hadesprojectoraddress', 2),
                         ('videoscreen.hadesprojectorpassword', 2), ('videoscreen.hadesprojectorconfirmed', 4),
                         ('videoscreen.hadesprojectortest', 2), ('videoscreen.hadesprojectorlens', 2),
                         # (1.2.3: the anamorphic mode of a JVC next to the lens memory of each class of shape)
                         ('videoscreen.hadesprojectorlensnarrow', 2), ('videoscreen.hadesprojectoranamorphicnarrow', 2),
                         ('videoscreen.hadesprojectorlenswidefrom', 2),
                         ('videoscreen.hadesprojectorlenswide', 2), ('videoscreen.hadesprojectoranamorphicwide', 2),
                         ('videoscreen.hadesprojectorlenswidest', 3), ('videoscreen.hadesprojectoranamorphicwidest', 3),
                         ('videoscreen.hadesprojectorlenswidestfrom', 3), ('videoscreen.hadesprojectorlenshold', 3),
                         # (1.2.3: the menus before SDR video, SDR in BT.2020 and DCI-P3 after it; the player controls
                         # inside a scope picture last)
                         ('videoscreen.hadesprojectorlensstop', 2), ('videoscreen.hadesprojectormodemenus', 2),
                         ('videoscreen.hadesprojectormodesdr', 2), ('videoscreen.hadesprojectormodesdr2020', 2),
                         ('videoscreen.hadesprojectormodesdrp3', 3),
                         ('videoscreen.hadesprojectormodehdr10', 2), ('videoscreen.hadesprojectormodehlg', 2),
                         ('videoscreen.hadesprojectormodedv', 2), ('videoscreen.hadesprojectormode3d', 2),
                         ('videoscreen.hadesprojectorstereo', 2),
                         ('videoscreen.hadesprojectorosd', 2)]),
    ],
    ('system', 'picturecalibration'): [
        # (3.0) the guide that measures the display with a colour meter, before what it makes
        ('0', None, [('videoscreen.hadesmeter', 1)]),
        # (the 3D LUT of the display, after the mapping to it: up to 1.2.3 a group of Display, expert)
        ('1', '62800', [('videoscreen.hadeslut3d', 3), ('videoscreen.hadeslut3dsdr', 3), ('videoscreen.hadeslut3dhdr', 3),
                         ('videoscreen.hadeslut3drange', 3), ('videoscreen.hadeslut3dsdrgamut', 3)]),
        ('2', '63800', [('videoscreen.hadespatterns', 2)]),
        # (3.0) the picture by hand: what corrects the display, and what changes the film
        ('3', '66731', [('videoscreen.hadesfinesdr', 2), ('videoscreen.hadesfinehdr', 2), ('videoscreen.hadesgreysdr', 3),
                         ('videoscreen.hadesgreyhdr', 3), ('videoscreen.hadesdisplaycolours', 3)]),
        ('4', '66741', [('videoscreen.hadesmapmidtones', 2), ('videoscreen.hadesmapshadows', 2),
                         ('videoscreen.hadesmapshoulder', 2), ('videoscreen.hadesmapstart', 2),
                         ('videoscreen.hadesmapcolour', 2), ('videoscreen.hadescurve', 3),
                         ('videoscreen.hadesscenerise', 3), ('videoscreen.hadesscenefall', 3),
                         ('videoscreen.hadesfilmpeak', 3), ('videoscreen.hadessaturation', 2),
                         ('videoscreen.hadeshue', 2)] +
         [('videoscreen.hades%s%s' % (what, of), 3) for what in ('sat', 'hue')
          for of in ('red', 'yellow', 'green', 'cyan', 'blue', 'magenta')] +
         [('videoscreen.hadesraisedblack', 2), ('videoscreen.hadescurves', 4)]),
        # (3.0) the shape of the screen
        ('5', '66831', [('videoscreen.hadesscreenshape', 1), ('videoscreen.hadesscreenat', 1),
                         ('videoscreen.hadesedgetop', 2), ('videoscreen.hadesedgebottom', 2),
                         ('videoscreen.hadesedgeleft', 2), ('videoscreen.hadesedgeright', 2),
                         ('videoscreen.hadesscreendv', 3), ('videoscreen.hadesscreenadjust', 1)]),
    ],
    ('player', 'videoplayer'): [
        ('1', None, [('videoplayer.hadesmkveditions', 2)]),
        ('2', None, [('videoplayer.adjustrefreshrate', 1), ('videoplayer.hadesadjustresolution', 1),
                        ('videoplayer.usedisplayasclock', 1), ('videoplayer.hadesmeasuredlatency', 2),
                        ('videoplayer.hadesactiveareazoom', 3)]),
        ('6', '62501', [('videoscreen.hadesplaybackmode', 2), ('videoscreen.hadeskodiplayerinfo', 2)]),
        ('3', None, [('videoplayer.hadesupscalerhd', 3), ('videoplayer.hadesfilmfields', 2)]),
        ('4', '14232', [('videoplayer.hades3ddepth', 2), ('videoplayer.hades3dbrighter', 2),
                        ('videoplayer.hades3dmvc', 3),
                        ('videoplayer.hades3dmvcbase', 3)]),
        ('5', None, []),
    ],
    ('player', 'subtitles'): [
        ('1', None, [('subtitles.align', 2), ('subtitles.hadesbars', 1), ('subtitles.hadesbarsmargin', 2)]),
        ('2', None, [('subtitles.bitmapzoom', 2), ('subtitles.bitmapposition', 2),
                     ('subtitles.hadesbitmapwhen', 2), ('subtitles.hadesbitmapedge', 2),
                     ('subtitles.hadesbitmaprange', 2)]),
        ('5', '14232', [('subtitles.hadesstereodepth', 3), ('subtitles.stereoscopicdepth', 2)]),
        ('3', None, []), ('4', None, []),
    ],
    ('system', 'audio'): [
        ('1', None, []), ('2', None, []),
        ('3', None, [('audiooutput.passthrough', 1), ('audiooutput.dtshdcorefallback', 2), ('audiooutput.hadespconaudio', 3),
                     ('audiooutput.hadeslivepassthrough', 3)]),
    ],
}
for key, spec in L.items():
    got = [g for g, _ in groups.get(key, [])]
    want = [g for g, _, _ in spec]
    check(got == want, f'{"/".join(key)}: the groups in the order {want} (found {got})')
    labels = dict(groups.get(key, []))
    for gid, label, settings in spec:
        if label is not None:
            check(labels.get(gid) == label, f'{"/".join(key)} group {gid}: heading #{label} (found #{labels.get(gid)})')
        last = -1
        for sid, level in settings:
            w = where.get(sid)
            if not w or w[:3] != key + (gid,):
                check(False, f'{sid}: in {"/".join(key)} group {gid} (found {"/".join(w[:3]) if w else "nowhere"})')
                continue
            check(w[3] > last, f'{sid}: in {"/".join(key)} group {gid}, after the one named before it')
            last = max(last, w[3])
            check(w[4] == level, f'{sid}: level {level} (found {w[4]})')

# (1.3) the categories of Hades for the picture right after Display in System, in this order, with their heading and help
CATS = [('display', '14220', '36603'), ('dolbyvision', '63700', '63701'), ('hdr', '63702', '63703'),
        ('television', '67700', '67701'), ('projector', '63704', '63705'), ('picturecalibration', '63706', '67280')]
sysc = [(c.get('id'), c.get('label'), c.get('help')) for c in root.findall("section[@id='system']/category")]
at = [c[0] for c in sysc].index('display') if 'display' in [c[0] for c in sysc] else 0
check(sysc[at:at + len(CATS)] == CATS, f'system: the categories {[c[0] for c in CATS]} in this order, with their '
      f'heading and help (found {sysc[at:at + len(CATS)]})')

# parents and dependencies
for sid, w in where.items():
    p = w[5]
    if p:
        # (Kodi's whitelist has its parent, the display mode, in the group General: a parent in an earlier group of
        # the same category is Kodi's own way too)
        pw = where.get(p)
        gs = [g for g, _ in groups[w[:2]]]
        if not pw or pw[:2] != w[:2] or (gs.index(pw[2]), pw[3]) > (gs.index(w[2]), w[3]):
            check(False, f'{sid}: its parent {p} is before it, in its category (found {"/".join(pw[:3]) if pw else "nowhere"})')
named = set(re.findall(r'(?:setting|parent)="([a-z0-9_]+\.[a-z0-9_.]+)"',
                       (tree / 'system/settings/settings.xml').read_text(encoding='utf-8')))
missing = sorted(n for n in named if n not in where)
check(not missing, f'every setting that a dependency or a parent names exists{": " + ", ".join(missing) if missing else ""}')

# the override files: Kodi looks for a setting in the section, category and group the file names
for f in overrides:
    o = ET.parse(f).getroot()
    n = 0
    for sec in o.findall('section'):
        for cat in sec.findall('category'):
            for grp in cat.findall('group'):
                for s in grp.findall('setting'):
                    n += 1
                    w = where.get(s.get('id'))
                    if w and w[:3] != (sec.get('id'), cat.get('id'), grp.get('id')):
                        check(False, f'{f.name}: {s.get("id")} named in {sec.get("id")}/{cat.get("id")} group {grp.get("id")}, '
                                     f'but it is in {"/".join(w[:3])}')
    print(f'note {f.name}: {n} settings named')

# the strings of the layout: core, Estuary's mirror, the three Spanish, the mapping
core = (tree / 'addons/resource.language.en_gb/resources/strings.po').read_text(encoding='utf-8')
est = {l: (tree / f'addons/skin.estuary/language/resource.language.{l}/strings.po').read_text(encoding='utf-8')
       for l in ('en_gb', 'es_es', 'es_ar', 'es_mx')}
base = (tree / 'xbmc/settings/dialogs/GUIDialogSettingsBase.cpp').read_text(encoding='utf-8')


def entry(t, i):
    m = re.search(r'msgctxt "#%d"\nmsgid "((?:[^"\\]|\\.)*)"\nmsgstr "((?:[^"\\]|\\.)*)"' % i, t)
    return m.groups() if m else None


for c in (62500, 62501, 62502):
    e = c - 8000
    ce = entry(core, c)
    ok = ce is not None and ce[0] != ''
    for l, t in est.items():
        ee = entry(t, e)
        ok = ok and ee is not None and ee[0] == ce[0] and (l == 'en_gb' or ee[1] != '')
    check(ok, f'core #{c} with its Estuary #{e}: the same English, translated in es_es, es_ar and es_mx')
check(re.search(r'if \(labelId >= 62500 && labelId <= 62502\)\s*return CGUIUtils::GetHadesString\(labelId, labelId - 8000\);',
                base) is not None, 'GetLocalizedString() maps #62500-#62502 to Estuary')
# every string of Hades that a settings file uses: mapped by GetLocalizedString() to its Estuary string, which has the
# same English and is translated
# (3.0: in SettingText(), which GetLocalizedString() returns)
start = base.index('std::string CGUIDialogSettingsBase::SettingText(')
body = base[start:base.index('\n}\n', start)]
mapped = {}
for m in re.finditer(r'if \(([^{;]*?labelId[^{;]*?)\)\s*return CGUIUtils::GetHadesString\(([^;]*)\);', body):
    cond, call = m.group(1), m.group(2)
    ids = {int(a) for a in re.findall(r'labelId == (\d+)', cond)}
    for a, b in re.findall(r'labelId >= (\d+) && labelId <= (\d+)', cond):
        ids.update(range(int(a), int(b) + 1))
    second = call.split(',', 1)[1].strip()
    for i in ids:
        if i not in mapped and re.fullmatch(r'[0-9 +()-]*', second.replace('labelId', str(i))):
            mapped[i] = eval(second.replace('labelId', str(i)))
used = set()
for f in sorted((tree / 'system/settings').glob('*.xml')):
    t = f.read_text(encoding='utf-8')
    used.update(int(x) for x in re.findall(r'(?:label|help)="(\d+)"', t))
    used.update(int(x) for x in re.findall(r'<formatlabel>(\d+)</formatlabel>', t))
hades = sorted(i for i in used if 59000 <= i < 66000)
# The menu help joins a translated warning, the actual path and the existing Estuary help.
menu = re.search(r'if \(labelId == 60991\)\s*\{([^{}]*)\}', body)
if (menu and re.findall(r'strings\.Get\((\d+)\)', menu[1]) == ['65803', '13000', '14220', '169']
        and 'CGUIUtils::GetHadesString(60991, 52191);' in menu[1]):
    mapped[60991] = 52191

# Kodi itself translates the sample rate and PCM controls. Check the installed overlay
# against the English source in every language. It must never hide a missing skin mapping.
audio = {65800, 65801, 65804, 65805, 65806, 65807, 65808}
bitmap = set(range(65820, 65830))
# The wait for a slow display and the badges of a video that starts are core strings as well.
others = {65900, 65901, 65910, 65911}
check(others.issubset(hades) and not others.intersection(mapped),
      'the wait for the display and the start badges use core strings in every skin')
check(bitmap.issubset(hades) and not bitmap.intersection(mapped),
      'bitmap subtitle choices use core strings in every skin')
switch = root.find(".//setting[@id='subtitles.bitmapposition']")
check(switch is not None and switch.get('type') == 'boolean' and switch.findtext('default') == 'false',
      'bitmap position remains a disabled-by-default switch')
for key, label in [('when', 65820), ('edge', 65825)]:
    setting = root.find(f".//setting[@id='subtitles.hadesbitmap{key}']")
    if setting is None:
        check(False, f'missing bitmap {key} setting')
        continue
    options = setting.findall('constraints/options/option')
    dependencies = setting.findall('dependencies/dependency')
    visible = [d for d in dependencies if d.get('type') == 'visible']
    enabled = [d for d in dependencies if d.get('type') == 'enable']
    check(setting.get('type') == 'integer' and setting.findtext('default') == '0'
          and setting.get('label') == str(label) and setting.get('help') == str(label + 1)
          and [(o.get('label'), o.text) for o in options] == [(str(label + 2 + n), str(n)) for n in range(3)]
          and setting.find("control[@type='list'][@format='string']") is not None,
          f'bitmap {key} keeps the default and all three saved choices')
    check(len(visible) == 1 and visible[0].get('setting') == 'subtitles.bitmapposition'
          and visible[0].get('operator') == 'is' and visible[0].text == 'true'
          and len(dependencies) == 1 + len(enabled),
          f'bitmap {key} is visible only if positioning is on')
    if key == 'when':
        check(not enabled, 'the condition can be chosen independently of the edge')
    else:
        check(len(enabled) == 1 and len(enabled[0]) == 1 and len(enabled[0].findall('and')) == 1
              and [(c.get('setting'), c.get('operator'), c.text) for c in enabled[0].findall('and/condition')]
              == [('subtitles.align', '!is', '0'), ('subtitles.hadesbars', 'is', '0')],
              'manual placement and black bar settings take precedence over edge placement')

overlay = tree / 'system/language-overlay'
languages = {p.name for p in (tree / 'addons/skin.estuary/language').glob('resource.language.*')
             if p.name not in {'resource.language.en_' + s for s in ('gb', 'au', 'us', 'nz')}}
problems = []
for language in sorted(languages):
    f = overlay / language / 'strings.po'
    po = f.read_text(encoding='utf-8') if f.is_file() else ''
    for i in sorted(audio | bitmap | others | {65802, 65803}):
        en, tr = entry(core, i), entry(po, i)
        if not en or not tr or not tr[1].strip() or en[0] != tr[0] or po.count(f'msgctxt "#{i}"') != 1:
            problems.append(f'{language} #{i}')
install = (tree / 'cmake/installdata/common/common.txt').read_text(encoding='utf-8')
resource = (tree / 'xbmc/resources/LocalizeStrings.h').read_text(encoding='utf-8')
overlay_ok = (len(languages) >= 71 and not problems and 'system/language-overlay/*' in install.splitlines()
              and '"special://xbmc/system/language-overlay/"' in resource)
check(overlay_ok, f'core translations in all {len(languages)} overlays, installed and loaded'
                  f'{": " + ", ".join(problems[:8]) if problems else ""}')
check(audio.issubset(hades) and not audio.intersection(mapped),
      'the seven audio string IDs come from the core, without a competing skin mapping')

amd = root.findall(".//setting[@id='videoscreen.hadesamdhdr10plusvrr']")
check(len(amd) == 1 and amd[0].get('type') == 'boolean' and amd[0].findtext('default') == 'false'
      and amd[0].get('label') == '62147' and amd[0].get('help') == '62148'
      and amd[0].find("./dependencies/dependency[@type='visible'][@name='supportsamdhdr10plusvrr']"
                      "[@on='property']") is not None
      and amd[0].findtext("./dependencies/dependency[@type='enable'][@setting='videoscreen.hadesvrrvideomode']"
                          "[@operator='!is']") == '0',
      'AMD HDR10+ with VRR starts off, depends on the active output and needs video VRR')
amd_bad = []
for lang in sorted(languages):
    cat = (tree / 'addons/skin.estuary/language' / lang / 'strings.po').read_text(encoding='utf-8')
    for i in (62147, 62148):
        en, tr = entry(core, i), entry(cat, i - 8000)
        if not en or not tr or en[0] != tr[0] or not all(token in tr[1] for token in ('AMD', 'HDMI', 'VRR', 'HDR10+')):
            amd_bad.append(f'{lang} #{i}')
check(not amd_bad, f'AMD HDMI label and help in all languages {amd_bad[:8]}')
# the settings of the player information (66100 to 66199): Kodi's own strings, in every language
panel = sorted(i for i in used if 66100 <= i < 66200)
panel_bad = [f'{lang} #{i}' for lang in sorted(languages) for i in panel
             if (lambda en, tr: not en or not tr or en[0] != tr[0] or not tr[1].strip())(
                 entry(core, i), entry((overlay / lang / 'strings.po').read_text(encoding='utf-8'), i))]
check(len(panel) == 11 and not panel_bad,
      f'the line over the video and the pages of Hades first: {len(panel)} strings, in every language {panel_bad[:8]}')
unmapped = [i for i in hades if i not in mapped and not (overlay_ok and i in (audio | bitmap | others))]
check(not unmapped, f'every Hades setting string is mapped to Estuary or checked in the core overlay '
                    f'({len(hades)} strings){": not #" + ", #".join(map(str, unmapped)) if unmapped else ""}')
bad = []
for i in hades:
    if i not in mapped:
        continue
    ce, e = entry(core, i), mapped[i]
    for l, t in est.items():
        ee = entry(t, e)
        if ce is None or ee is None or ee[0] != ce[0] or (l != 'en_gb' and ee[1] == ''):
            bad.append(f'#{i}->#{e} {l}')
check(not bad, f'... with the same English in Estuary, translated in es_es, es_ar and es_mx'
               f'{": " + ", ".join(bad[:12]) if bad else ""}')
# the reset of Hades: every setting of Hades in the settings files, in HADES_RESET or HADES_RESET_KEPT, in only one
display = (tree / 'xbmc/settings/DisplaySettings.cpp').read_text(encoding='utf-8')


def reset_list(name):
    m = re.search(r'constexpr std::string_view %s\[\] = \{(.*?)\};' % name, re.sub(r'//[^\n]*', '', display), re.S)
    return re.findall(r'"([^"]+)"', m.group(1)) if m else []


reset, kept = reset_list('HADES_RESET'), reset_list('HADES_RESET_KEPT')
xmls = ''.join(f.read_text(encoding='utf-8') for f in sorted((tree / 'system/settings').glob('*.xml')))
ours = re.findall(r'<setting id="([^"]*\.hades[^"]*)"', xmls)
neither = [i for i in ours if i not in reset and i not in kept]
both = sorted(set(reset) & set(kept))
check(reset and kept and not neither and not both,
      f'every setting of Hades in the settings files ({len(ours)}) is in one list of the reset of Hades '
      f'({len(reset)} reset, {len(kept)} kept){": in neither " + ", ".join(neither) if neither else ""}'
      f'{": in both " + ", ".join(both) if both else ""}')
asked = reset_list('HADES_RESET_ASKED')
check(asked and not set(asked) - set(reset) and not set(asked) & set(reset_list('HADES_RESET_AT_START')),
      f'the {len(asked)} settings that the reset of Hades asks for apart are of those that it puts back')
# the buttons of Hades: each is named where some part of Kodi says which settings it listens to
names = {}
for f in sorted((tree / 'xbmc').rglob('*.h')):
    for name, value in re.findall(r'constexpr\s+(?:auto|std::string_view|const char\s*\*)\s+(\w+)\s*=\s*"([^"]+)"',
                                  f.read_text(encoding='utf-8', errors='replace')):
        names.setdefault(name, set()).add(value)
buttons = re.findall(r'<setting id="([^"]*\.hades[^"]*)" type="action"', xmls)
heard = set()
for f in sorted((tree / 'xbmc').rglob('*.cpp')):
    text = f.read_text(encoding='utf-8', errors='replace')
    for call in re.findall(r'RegisterCallback\(.*?\);', text, re.S):
        heard.update(re.findall(r'"([^"]+)"', call))
        heard.update(*(names.get(n, ()) for n in re.findall(r'\w+', call)))
deaf = [i for i in buttons if i not in heard]
check(buttons and not deaf, f'every button of Hades in the settings ({len(buttons)}) does something when it is pressed'
                            f'{": nobody listens to " + ", ".join(deaf) if deaf else ""}')
ishdr = root.find(".//setting[@id='winsystem.ishdrdisplay']")
check(ishdr is not None and ishdr.get('help') == '62502', 'Adjust display HDR mode has the help of Hades (#62502)')
# no text of the settings says the old places of what moved
old = [s for s in ('(Player > Videos) is off', '> Submit Log)', 'Display, Expert level).') if s in core + est['en_gb']]
check(not old, f'no string names an old place{": " + ", ".join(old) if old else ""}')
print('SETTINGS-LAYOUT', 'ALL PASSED' if not fails else f'FAILED ({fails})')
sys.exit(1 if fails else 0)
