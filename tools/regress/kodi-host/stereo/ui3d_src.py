# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# ui3d_src.py <Kodi tree> <packages/mediacenter of LibreELEC>: what the pages of 3D say and do (3.0):
#  - the test patterns of 3D (HadesPatterns3D.h) against what makes them (gen_patterns.py of hades-patterns): the same
#    files, a card for each chapter in the same order, the same time for each; each name and sentence in English and in
#    the Spanish of Spain, Argentina and Mexico; the chosen card started at its chapter, and its sentence said once
#    when it comes up, in every file opened;
#  - the 3D menu of the player: the same actions, texts, states and conditions in Estuary and in the Hades skin, which
#    has its own copy of that page.
# Prints FAIL lines and UI3D-SRC PASSED or FAILED (n) last.
import importlib.util
import os
import re
import sys
import xml.etree.ElementTree as ET

K, M = sys.argv[1:3]
fails = []


def need(cond, text):
    if not cond:
        fails.append(text)
        print('FAIL: ' + text)


def read(p):
    return open(os.path.join(K, p), encoding='utf-8').read()


# ---------------------------------------------------------------------------------------------- the patterns
sys.dont_write_bytecode = True
spec = importlib.util.spec_from_file_location('gen_patterns', os.path.join(M, 'hades-patterns/patterns/gen_patterns.py'))
gen = importlib.util.module_from_spec(spec)
spec.loader.exec_module(gen)
gen.load_clips(os.path.abspath(os.path.join(M, 'hades-check/clips')))
header = read('xbmc/settings/HadesPatterns3D.h')
made = [f['file'] for f in gen.FORMATS if 'eye' in f]
need(re.findall(r'File\{"([^"]+)"', header) == made and len(made) == 3, 'the files of gen_patterns.py: %s' % made)
cards = [(int(a), int(b)) for a, b in re.findall(r'Card\{(\d+), (\d+)\}', header)]
# what the name of each chapter begins with, and what Kodi calls that card
SAME = (('Which eye:', 'Which eye sees what'), ('Crosstalk by colour:', 'What leaks from one eye to the other'),
        ('Crosstalk, measured:', 'How much leaks'), ('Resolution of each eye:', 'Detail of each eye'), ('Depth:', 'Depth'),
        ('Both eyes: PLUGE:', 'Black in 3D'), ('Both eyes: White clipping:', 'White in 3D'),
        ('Both eyes: Grey ramp:', 'Greys in 3D'))
names = [c[0] for c in gen.cards_3d()]
need(len(names) == len(cards) == len(SAME) and all(n.startswith(s[0]) for n, s in zip(names, SAME)),
     'a card for each chapter (%d and %d)' % (len(cards), len(names)))
need('HOLD_MS = 3600 * 1000' in header and gen.HOLD_MS == 3600 * 1000, 'the time of each card')


def strings(path):
    return {int(n): (i, s) for n, i, s in re.findall(r'msgctxt "#(\d+)"\nmsgid "(.*)"\nmsgstr "(.*)"\n', read(path))}


english = strings('addons/resource.language.en_gb/resources/strings.po')
said = [n for f in re.findall(r'File\{"[^"]+", (\d+), (\d+)\}', header) for n in map(int, f)] + [n for c in cards for n in c]
need(len(set(said)) == len(said) == 2 * (len(made) + len(cards)), 'a text of its own for each')
need([english.get(c[0], ('',))[0] for c in cards] == [s[1] for s in SAME], 'the cards named in the order of the chapters')
for lang in ('es_es', 'es_ar', 'es_mx'):
    there = strings('system/language-overlay/resource.language.%s/strings.po' % lang)
    bad = [n for n in said if n not in english or there.get(n, ('', ''))[0] != english[n][0] or
           there[n][1] in ('', english[n][0])]
    need(not bad, '%s: texts not translated: %s' % (lang, bad))

shown = re.search(r'void ShowHadesPatterns\(\)\n\{.*?\n\}\n', read('xbmc/settings/DisplaySettings.cpp'), re.S).group(0)
need('start = card * KODI::PATTERNS3D::HOLD_MS;' in shown and 'item.SetStartOffset(start);' in shown,
     'the card chosen is where the file starts')
player = read('xbmc/cores/VideoPlayer/VideoPlayer.cpp')
need(player.count('m_hadesPatterns = IsHadesPatterns(m_item);') ==
     len(re.findall(r'm_hadesPatterns = IsHadesPatterns\(m_item\);\n +m_hadesCard = 0;', player)) == 2,
     'the first card of every file is told')
need('if (m_hadesPatterns && state.chapter != m_hadesCard)\n  {\n    m_hadesCard = state.chapter;' in player and
     'strings.Get(card->what)' in player, 'each card told once, when it comes up')

# --------------------------------------------------------------------------------------------- the 3D menu
def menu(path):
    out = []
    for c in ET.parse(path).getroot().find("./include[@name='SettingsDialog3DContent']").findall('control'):
        out.append((c.get('id'), c.get('type'), c.findtext('label'), [e.text for e in c.findall('onclick')],
                    c.findtext('selected'), c.findtext('visible')))
    return out


estuary = menu(os.path.join(K, 'addons/skin.estuary/xml/Includes_SettingsDialog.xml'))
hades = menu(os.path.join(M, 'kodi-theme-Hades/overlay/xml/Includes_SettingsDialog.xml'))
need(estuary == hades, 'the 3D menu of the two skins: %s and %s' % ([c[3] for c in estuary], [c[3] for c in hades]))
need([c[3] for c in estuary] == [['ToggleStereoMode'], ['StereoMode'], ['StereoModeToMono'], ['StereoSwapEyes'],
                                 ['StereoPictureDepth']], 'what the 3D menu does')

print('UI3D-SRC PASSED' if not fails else 'UI3D-SRC FAILED (%d)' % len(fails))
sys.exit(1 if fails else 0)
