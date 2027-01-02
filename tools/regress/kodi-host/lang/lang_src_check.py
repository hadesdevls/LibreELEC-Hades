#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# lang_src_check.py <Kodi tree>: in the source, the translations that the build brings over Kodi's language add-ons
# (system/language-overlay, read by xbmc/resources/LocalizeStrings.cpp):
#   - the folder is installed (cmake/installdata/common/common.txt) and is the one the code reads;
#   - every file of it is <language add-on>/strings.po (the core) or <language add-on>/<add-on id>.po, of an add-on of
#     the tree with English strings, never for English;
#   - every entry has a numeric id, a translation, an empty line after it (Kodi reads the entries between empty lines:
#     two entries without one are one, and the second is lost), no twin, and as its msgid the English text of this
#     tree, byte for byte. An entry made from another English text is never shown (LocalizeStrings.cpp leaves it
#     out): here it fails, so that it is translated again rather than carried along unused.
#   - a langinfo.xml there, for a language that Kodi publishes without one, is of that language, and says its country, its
#     dates and its times as CLangInfo reads them. It may be alone, for a language that has no texts of this build;
#   - the sample rate list still accepts the stored values and every core overlay has the new rate, help, PGS label and menu resolution,
#     plus both bitmap placement lists, their help and the picture profile conditions.
# And what each language of the interface calls the others (system/language-names, the same file): the folder installed
# and read, a file for every language of the overlay that has names, each line a tag and a name, no tag twice, the
# languages of most films in all of them, the licence of the names, and no window of Estuary that shows a code.
# Before the files of the tree, it shows on entries made up for it that each of those faults is found.
# Prints "FAIL: ..." for each fault and a last line "ALL PASSED: ..." or "NOT ALL PASSED: ...".
import os
import re
import sys
import xml.etree.ElementTree as ET

FOLDER = 'system/language-overlay'
LANG = re.compile(r'^resource\.language\.[a-z]{2,3}(_[a-z]{2,4})?(@latin)?$')
QUOTED = re.compile(r'"((?:[^"\\]|\\.)*)"')

fails = []
checks = 0


def check(ok, what):
    global checks
    checks += 1
    if not ok:
        fails.append(what)
        print('FAIL: ' + what)


def field(block, key):
    """The value of msgctxt/msgid/msgstr in an entry, its lines joined (None if absent)."""
    m = re.search(r'^' + key + r' ("(?:[^"\\]|\\.)*")((?:\n"(?:[^"\\]|\\.)*")*)', block, re.M)
    if not m:
        return None
    return ''.join(QUOTED.findall(m.group(1) + m.group(2)))


def entries(text):
    """(entry number, block) of a .po file split as Kodi splits it: at each empty line."""
    return [b for b in text.replace('\r\n', '\n').split('\n\n') if b.strip()]


def english(path):
    out = {}
    for block in entries(open(path, encoding='utf-8').read()):
        ctxt = field(block, 'msgctxt')
        if ctxt and ctxt.startswith('#') and ctxt[1:].isdigit():
            out[int(ctxt[1:])] = field(block, 'msgid')
    return out


# The original text and the overlay must agree even when the language
# add-on predates a new Hades setting. Higher IDs are direct lookups,
# unlike the older settings that use labels from the skin.
OVERLAY_START = 65800
REQUIRED = set(range(66023, 66050)) | {66632, 66633} | set(range(67447, 67452))


def coverage_errors(core, labels):
    missing = {key for key, original in core.items() if key >= OVERLAY_START and original}
    missing.update(REQUIRED)
    for key in sorted(missing):
        original = core.get(key) or ''
        value = (labels.get(key) or '').strip()
        if not original or not value:
            yield 'missing text #%d' % key
            continue
        if (sorted(re.findall(r'{[^{}]*}', original)) != sorted(re.findall(r'{[^{}]*}', value))
                or any(original.count(c) != value.count(c) for c in '{}')):
            yield 'incorrect placeholders #%d' % key


# US English is English: its catalog has the texts with a word that is written in another way there, and the rest are read
# from en_gb. So no British spelling is left in it, in what it has and in what it reads, and nothing is in it for nothing.
AMERICAN = 'resource.language.en_us'
BRITISH = re.compile(r'(?<![\w./])(?:colou?r(?<=our)\w*|grey\w*|centre\w*|favour\w*|behaviour\w*|neighbour\w*|licence\w*|programme[sd]?|analogue\w*|'
                     r'analys(?:e[srd]*|ing)|aerials?|\w+isations?|(?:recogn|local|organ|optim|normal|synchron|initial|minim|maxim|custom)is(?:e[srd]*|ing)|'
                     r'(?:cancel|label|travel|model|level)l(?:ed|ing))(?!\w)', re.I)


def american_errors(core, labels):
    for key, original in sorted(core.items()):
        value = labels.get(key)
        if value is None:
            if key >= OVERLAY_START and BRITISH.search(original or ''):
                yield 'British spelling #%d, read from en_gb' % key
            continue
        if BRITISH.search(value):
            yield 'British spelling #%d' % key
        if value == original:
            yield 'the same as in en_gb #%d' % key
        if (sorted(re.findall(r'{[^{}]*}', original)) != sorted(re.findall(r'{[^{}]*}', value))
                or any(original.count(c) != value.count(c) for c in '{}')):
            yield 'incorrect placeholders #%d' % key


def american_tests():
    core = {65900: 'The colour of {0}', 65901: 'Sound', 31: 'Colour'}
    check(not list(american_errors(core, {65900: 'The color of {0}'})), 'rejected a right catalog of US English')
    for labels, said in (({}, 'British spelling #65900, read from en_gb'), ({65900: 'The colour of the {0}'}, 'British spelling #65900'),
                         ({65900: 'The color'}, 'incorrect placeholders #65900'), ({65900: 'The color of {0}', 65901: 'Sound'}, 'the same as in en_gb #65901')):
        check(list(american_errors(core, labels)) == [said], 'US English: not told: ' + said)


def coverage_tests():
    sample = dict.fromkeys(REQUIRED, 'Example')
    sample[66024] = 'Move {0}'
    check(not list(coverage_errors(sample, sample)), 'rejected complete overlays')
    for key in REQUIRED:
        partial = dict(sample)
        del partial[key]
        check(list(coverage_errors(sample, partial)) == ['missing text #%d' % key],
              'accepted missing overlay #%d' % key)
    for broken in ('   ', 'Move', 'Move {1}', 'Move {0} {0}', 'Move {0}}'):
        check(bool(list(coverage_errors(sample, {**sample, 66024: broken}))),
              'accepted a broken move label')
    check(list(coverage_errors({**sample, 69999: 'New'}, sample)) == ['missing text #69999'],
          'did not require a new core label in all overlays')


def faults(text, en, labels=None):
    """What is wrong in the text of one file, against the English strings en {id: msgid}."""
    out = []
    blocks = entries(text)
    if not blocks or field(blocks[0], 'msgid') != '' or field(blocks[0], 'msgctxt') is not None:
        out.append('no header entry (msgid "") first')
        return out
    seen = set()
    for n, block in enumerate(blocks[1:], 2):
        if len(re.findall(r'^msgctxt ', block, re.M)) != 1 or len(re.findall(r'^msgid ', block, re.M)) != 1:
            out.append('entry %d is not one entry (an empty line missing?)' % n)
            continue
        ctxt, msgid, msgstr = field(block, 'msgctxt'), field(block, 'msgid'), field(block, 'msgstr')
        if not ctxt or not ctxt.startswith('#') or not ctxt[1:].isdigit():
            out.append('entry %d has no numeric id' % n)
            continue
        i = int(ctxt[1:])
        if labels is not None and i >= OVERLAY_START:
            labels[i] = msgstr
        if i in seen:
            out.append('id %d twice' % i)
        seen.add(i)
        if i not in en:
            out.append('id %d: no such English string' % i)
        elif msgid != en[i]:
            out.append('id %d: made from another English text' % i)
        if not msgstr:
            out.append('id %d: no translation' % i)
    return out


def self_test(en):
    """Each fault of faults() found on entries made up for it, and none on good ones."""
    good = sorted(i for i in en if en[i])[:2]
    a, b = good
    head = 'msgid ""\nmsgstr ""\n"Content-Type: text/plain; charset=UTF-8\\n"\n\n'
    def entry(i, msgid, msgstr='x'):
        return 'msgctxt "#%d"\nmsgid "%s"\nmsgstr "%s"\n\n' % (i, msgid, msgstr)
    cases = [
        ('good entries', head + entry(a, en[a]) + entry(b, en[b]), 0),
        ('made from another English text', head + entry(a, en[a] + ' (before)'), 1),
        ('an id the English lacks', head + entry(9999999, 'Nothing'), 1),
        ('no translation', head + entry(a, en[a], ''), 1),
        ('an id twice', head + entry(a, en[a]) + entry(a, en[a]), 1),
        ('two entries without an empty line', head + entry(a, en[a]).rstrip('\n') + '\n' + entry(b, en[b]), 1),
        ('no header', entry(a, en[a]), 1),
    ]
    for what, text, want in cases:
        got = faults(text, en)
        check(len(got) == want, 'self-test, %s: %d fault(s) found, %d expected (%s)' % (what, len(got), want,
                                                                                     '; '.join(got)))


# The stored value is in Hz. An audio setting written by an older release
# must remain one of the integer choices even after adding a rate.
RATES = [(34124, 44100), (34125, 48000), (34126, 88200), (34127, 96000),
         (65800, 176400), (34128, 192000), (34129, 352800), (34130, 384000)]


def divided_labels(labels):
    def rates(key):
        return re.findall(r'\d+[.,]\d+', labels.get(key) or '')
    point = ',' if labels.get(65800) == '176,4' else '.'
    return (rates(65804) == ['352' + point + '8'] and
            rates(65805) == ['176' + point + '4', '88' + point + '2'] and
            [labels.get(key) for key in (65806, 65807, 65808)] == ['DSD64', 'PCM', 'DSD64 + PCM'])


def bitmap_labels(labels):
    if any(not (labels.get(i) or '').strip() for i in range(65820, 65830)):
        return False
    return all(len({labels[i].strip() for i in ids}) == len(ids)
               for ids in [(65820, 65825), (65821, 65826), (65822, 65823, 65824), (65827, 65828, 65829)])


def picture_labels(labels):
    words = [(labels.get(i) or '').strip() for i in range(65830, 65838)]
    return all(words) and len(set(words)) == len(words)


EQUALIZER = [65817, 65818, 65819, 65838, *range(65840, 65844), *range(65845, 65849)]


def equalizer_labels(labels):
    words = {i: (labels.get(i) or '').strip() for i in EQUALIZER}
    if not all(words.values()) or len(set(words.values())) != len(words):
        return False
    if 'PCM' not in words[65838] or '64' not in words[65846] or 'dB' not in words[65848]:
        return False
    return all((s.count('{0}') == (i in (65847, 65848)) and
                not any(c in s.replace('{0}', '') for c in '{}')) for i, s in words.items())


# The equalizer of one output: its name goes in those that speak of it. A language can still lack them all.
OWN_EQUALIZER = {66650: 1, 66651: 0, 66652: 1, 66653: 0, 66654: 1}


def own_equalizer_labels(labels):
    words = [(labels.get(i) or '').strip() for i in OWN_EQUALIZER]
    if not all(words) or len(set(words)) != len(words):
        return False
    return all(s.count('{0}') == n and not any(c in s.replace('{0}', '') for c in '{}')
               for s, n in zip(words, OWN_EQUALIZER.values()))


# (3.0) The menu of all that is done to PCM, the equalizer's own part of it, the correction of the room and the
# speakers. How many values go in each text: none where it is not here.
PCM_VALUES = {66571: 1, 66572: 2, 66574: 1, 66575: 1, 66577: 1, 66582: 1, 66583: 2, 66585: 1, 66589: 1,
              66656: 1, 66657: 2, 66706: 1, 66711: 1}
PCM_MENU = [*range(66560, 66590), *range(66655, 66660), *range(66700, 66730)]


def pcm_menu_labels(labels):
    words = {i: (labels.get(i) or '').strip() for i in PCM_MENU}
    if not all(words.values()):
        return False
    return all(sorted(re.findall(r'{[^}]*}', s)) == ['{%d}' % n for n in range(PCM_VALUES.get(i, 0))] and
               s.count('{') == s.count('}') == PCM_VALUES.get(i, 0) for i, s in words.items())


def equalizer_menu(k, core):
    menu = ET.parse(os.path.join(k, 'system/settings/settings.xml'))
    entries = menu.findall('.//setting[@id="audiooutput.hadesequalizer"]')
    check(len(entries) == 1 and entries[0].get('label') == '66700' and
          entries[0].get('help') == '66701' and entries[0].get('type') == 'action' and
          entries[0].findtext('level') == '2' and entries[0].find('default') is None and
          entries[0].find('control[@type="button"][@format="action"]') is not None,
          'the menu of the equalizer, the room and the speakers must be an explicit action')
    check(pcm_menu_labels(core), 'missing labels of the room correction or the speakers in English')
    for key in PCM_MENU:
        for broken in ('', 'a {0} {1} {2}', 'a {'):
            check(not pcm_menu_labels({**core, key: broken}), 'invalid label of the PCM menu accepted: #%d' % key)
    check(equalizer_labels(core), 'missing PCM equalizer labels in English')
    check(own_equalizer_labels(core), 'missing labels of the equalizer of one output in English')
    for key, names in OWN_EQUALIZER.items():
        for broken in ('', 'a {1}', 'a {0} {0}', 'a' if names else 'a {0}'):
            check(not own_equalizer_labels({**core, key: broken}), 'invalid label of one output accepted: #%d' % key)
    for n, key in enumerate(EQUALIZER):
        missing = dict(core)
        missing.pop(key, None)
        check(not equalizer_labels(missing), 'missing equalizer label accepted: #%d' % key)
        same = dict(core)
        same[key] = core.get(EQUALIZER[n - 1])
        check(not equalizer_labels(same), 'duplicate equalizer label accepted: #%d' % key)
    for broken in ('line', 'line {1}', 'line {0} {0}', 'line {0}}'):
        check(not equalizer_labels({**core, 65847: broken}), 'invalid line placeholder accepted')
        check(not equalizer_labels({**core, 65848: broken + ' dB'}), 'invalid volume placeholder accepted')


def rate_options(k, core):
    root = ET.parse(os.path.join(k, 'system/settings/settings.xml'))
    settings = root.findall('.//setting[@id="audiooutput.samplerate"]')
    check(len(settings) == 1, 'expected one sample rate setting')
    if len(settings) != 1:
        return
    setting = settings[0]
    check(setting.get('type') == 'integer' and setting.findtext('default') == '48000',
          'the sample rate must default to 48000 Hz')
    options = setting.findall('constraints/options/option')
    found = [(o.get('label'), o.text) for o in options]
    check(found == [(str(label), str(hz)) for label, hz in RATES],
          'sample rate labels or values changed: %r' % found)
    for label, hz in RATES:
        check(core.get(label) == '%.1f' % (hz / 1000), 'wrong kHz label for %d Hz' % hz)
    check(setting.get('help') == '65801' and bool(core.get(65801)),
          'missing help for Fixed and S/PDIF')
    choices = root.findall('.//setting[@id="audiooutput.hadespcmdivide"]')
    check(len(choices) == 1, 'expected one integer downsampling preference')
    if len(choices) != 1:
        return
    preference = choices[0]
    check(preference.get('type') == 'integer' and preference.findtext('level') == '3' and
          preference.findtext('default') == '0', 'integer downsampling must be opt-in at Expert level')
    check(preference.get('label') == '65804' and preference.get('help') == '65805' and
          core.get(351) == 'Off' and divided_labels(core), 'incorrect downsampling labels')
    labels = [(o.get('label'), o.text) for o in preference.findall('constraints/options/option')]
    check(labels == [('351', '0'), ('65806', '1'), ('65807', '2'), ('65808', '3')],
          'wrong source mapping for integer downsampling')
    visible = preference.findall('dependencies/dependency[@type="visible"]')
    check(len(visible) == 1 and visible[0].get('name') == 'aesettingvisible' and
          visible[0].get('setting') == 'audiooutput.audiodevice' and
          visible[0].text == preference.get('id'), 'missing output check for integer downsampling')
    enabled = preference.findall('dependencies/dependency[@type="enable"]/and/condition')
    check(sorted((x.get('setting', ''), x.get('operator', ''), x.text or '') for x in enabled) ==
          [('audiooutput.config', '!is', '1'), ('audiooutput.hadespcmlimit', 'is', 'true')],
          'integer downsampling depends on variable rate and display limits')


def langinfo_errors(text, lang):
    '''What is wrong in how a language writes its dates, times and temperatures (CLangInfo::Load, xbmc/LangInfo.cpp)'''
    try:
        root = ET.fromstring(text)
    except ET.ParseError as e:
        return ['no XML (%s)' % e]
    if root.tag != 'language' or root.get('locale') != lang.split('.')[2].split('_')[0]:
        return ['the language of %s, not of %s' % (root.get('locale'), lang)]
    out, regions = [], root.findall('regions/region')
    if not regions:
        out.append('no region')
    for region in regions:
        name, time = region.get('name'), region.find('time')
        if not name or not re.fullmatch('[A-Z]{2}', region.get('locale') or ''):
            out.append('a region without its name or its country')
        for tag, of in (('dateshort', 'DMY'), ('datelong', 'DMY'), ('tempunit', None), ('speedunit', None)):
            said = region.findtext(tag) or ''
            if not said or of and not set(of) <= set(said):
                out.append('%s: %s is %r' % (name, tag, said))
        if time is None or not re.match('[Hh]{1,2}:mm:ss', time.text or '') or ('h' in time.text) != bool(time.get('symbolAM')):
            out.append('%s: its time' % name)
    return out


NAMES = 'system/language-names'
# Unicode has no more than two names in Silesian; US English reads them where en_gb does
WITHOUT_NAMES = {'resource.language.szl', AMERICAN}
OF_MOST_FILMS = {'en', 'es', 'fr', 'de', 'it', 'pt', 'ru', 'ja', 'zh', 'ko', 'ar', 'hi', 'tr', 'und'}
CODE_SHOWN = re.compile(r'\$INFO\[(?:VideoPlayer\.(?:Audio|Subtitles)Language|ListItem\.(?:First)?(?:Audio|Subtitle)Language|'
                        r'ListItem\.Property\((?:Audio|Subtitle)Language\.\d+\))[],]')


def language_names(k, common, header, languages):
    check(NAMES + '/*' in common, 'the names of the languages are not installed (cmake/installdata/common/common.txt)')
    check('LANGUAGE_NAMES_FOLDER = "special://xbmc/' + NAMES + '/"' in header,
          'LocalizeStrings.h does not read special://xbmc/' + NAMES + '/')
    folder = os.path.join(k, NAMES)
    check(os.path.isfile(os.path.join(folder, 'README.txt')) and
          'UNICODE LICENSE V3' in open(os.path.join(folder, 'LICENSE.txt'), encoding='utf-8').read(),
          'the names of the languages without what they are and their licence')
    want = {l + '.txt' for l in languages if os.path.isfile(os.path.join(k, FOLDER, l, 'strings.po'))} - {l + '.txt' for l in WITHOUT_NAMES}
    have = {f for f in os.listdir(folder)} - {'README.txt', 'LICENSE.txt'}
    check(want == have, 'names of the languages: %s' % sorted(want ^ have))
    for name in sorted(have):
        lines = open(os.path.join(folder, name), encoding='utf-8').read().split('\n')
        rows = [line.split('\t') for line in lines[:-1]]
        tags = [row[0].lower() for row in rows]
        check(lines[-1] == '' and all(len(row) == 2 and row[1].strip() and re.fullmatch(r'[A-Za-z0-9-]+', row[0])
                                      for row in rows), name + ': a line that is not a tag and a name')
        check(len(tags) == len(set(tags)), name + ': a language twice')
        check(OF_MOST_FILMS <= set(tags), '%s: no name for %s' % (name, sorted(OF_MOST_FILMS - set(tags))))
    skin = os.path.join(k, 'addons/skin.estuary/xml')
    shown = [name for name in sorted(os.listdir(skin)) if name.endswith('.xml') and
             CODE_SHOWN.search(open(os.path.join(skin, name), encoding='utf-8').read())]
    check(not shown, 'Estuary shows the code of a language: %s' % shown)


def main():
    k = sys.argv[1]
    common = open(os.path.join(k, 'cmake/installdata/common/common.txt'), encoding='utf-8').read().split('\n')
    check(FOLDER + '/*' in common, 'the folder is not installed (cmake/installdata/common/common.txt)')
    header = open(os.path.join(k, 'xbmc/resources/LocalizeStrings.h'), encoding='utf-8').read()
    check('LANGUAGE_OVERLAY_FOLDER = "special://xbmc/' + FOLDER + '/"' in header,
          'LocalizeStrings.h does not read special://xbmc/' + FOLDER + '/')
    check(os.path.isfile(os.path.join(k, FOLDER, 'README.txt')), 'no ' + FOLDER + '/README.txt')
    core = english(os.path.join(k, 'addons/resource.language.en_gb/resources/strings.po'))
    self_test(core)
    coverage_tests()
    american_tests()
    rate_options(k, core)
    equalizer_menu(k, core)
    check(picture_labels(core), 'missing or ambiguous English picture profile conditions')
    for key in range(65830, 65838):
        missing = dict(core)
        missing.pop(key, None)
        check(not picture_labels(missing), 'missing picture profile label accepted: #%d' % key)
        same = dict(core)
        same[key] = core.get(key + 1 if key < 65837 else 65830)
        check(not picture_labels(same), 'duplicate picture profile label accepted: #%d' % key)
    check(bitmap_labels(core), 'incomplete English bitmap controls')
    for key in range(65820, 65830):
        missing = dict(core)
        missing.pop(key, None)
        check(not bitmap_labels(missing), 'missing bitmap label accepted: #%d' % key)
    for key in (65822, 65827):
        same = dict(core)
        same[key] = core.get(key + 1)
        check(not bitmap_labels(same), 'duplicate bitmap choice accepted: #%d' % key)
    # (told of the menus and of the SDR videos alike: the size and the rate)
    check(core.get(65803) == "For Dolby Vision here, use 3840×2160 at 60 Hz or less.", "missing Dolby Vision menu mode")
    check("'Adjust display refresh rate'" in (core.get(66281) or ""), "missing the setting that SDR videos in Dolby Vision need")
    check(core.get(65802) == "Includes forced lines", "missing PGS observation label")
    files = entries_total = 0
    top = os.path.join(k, FOLDER)
    languages = sorted(os.listdir(top)) if os.path.isdir(top) else []
    language_names(k, common, header, languages)
    check(len([name for name in languages if LANG.fullmatch(name)]) >= 72,
          'fewer than 72 translation catalogs alongside the English original')
    # Every non-English translation shipped with Estuary needs the core help too.
    for lang in os.listdir(os.path.join(k, 'addons/skin.estuary/language')):
        if LANG.fullmatch(lang) and not lang.startswith('resource.language.en_'):
            check(lang in languages and os.path.isdir(os.path.join(top, lang)), lang + ': missing overlay')
    for lang in languages:
        path = os.path.join(top, lang)
        if not os.path.isdir(path):
            continue
        check(LANG.match(lang) is not None and lang != 'resource.language.en_gb',
              '%s: not the id of a language add-on other than English' % lang)
        # (3.1.1: a language that this build has no texts of may be here only for how its dates are written)
        check(os.path.isfile(os.path.join(path, 'strings.po')) or os.listdir(path) == ['langinfo.xml'], lang + ': missing core translations')
        for name in sorted(os.listdir(path)):
            rel = '%s/%s/%s' % (FOLDER, lang, name)
            if name == 'langinfo.xml':
                for error in langinfo_errors(open(os.path.join(path, name), encoding='utf-8').read(), lang):
                    check(False, '%s: %s' % (rel, error))
                continue
            if not name.endswith('.po'):
                check(False, rel + ': not a .po file')
                continue
            part = name[:-3]
            if part == 'strings':
                en = core
            else:
                cands = [os.path.join(k, 'addons', part, 'language/resource.language.en_gb/strings.po'),
                         os.path.join(k, 'addons', part, 'resources/language/resource.language.en_gb/strings.po')]
                found = [c for c in cands if os.path.isfile(c)]
                check(bool(found), rel + ': no add-on %s with English strings in the tree' % part)
                if not found:
                    continue
                en = english(found[0])
            text = open(os.path.join(path, name), encoding='utf-8').read()
            labels = {} if part == 'strings' else None
            files += 1
            entries_total += max(0, len(entries(text)) - 1)
            for f in faults(text, en, labels):
                check(False, '%s: %s' % (rel, f))
            if labels is not None and lang == AMERICAN:
                for error in american_errors(core, labels):
                    check(False, rel + ': ' + error)
            elif labels is not None:
                for error in coverage_errors(core, labels):
                    check(False, rel + ': ' + error)
                check(labels.get(65800) in ('176.4', '176,4'), rel + ': missing or incorrect 176.4 kHz label')
                check(bool((labels.get(65802) or '').strip()), rel + ': missing PGS observation label')
                check(bitmap_labels(labels), rel + ': missing or ambiguous bitmap options')
                check(picture_labels(labels), rel + ': missing or ambiguous picture profile conditions')
                check(equalizer_labels(labels), rel + ': missing PCM equalizer labels, line number or dB')
                check(own_equalizer_labels(labels) or not any(labels.get(i) for i in OWN_EQUALIZER),
                      rel + ': missing labels of the equalizer of one output, or its name')
                check(divided_labels(labels), rel + ': incorrect downsampling translation')
                resolution = labels.get(65803) or ''
                check(resolution.count("3840×2160") == 1 and "Dolby Vision" in resolution,
                      rel + ": missing or incorrect Dolby Vision menu resolution")
                help_text = labels.get(65801) or ''
                check('PCM' in help_text and 'S/PDIF' in help_text, rel + ': missing PCM or S/PDIF help')
            check(True, rel)
    summary = '%d checks (%d files of translations, %d entries)' % (checks, files, entries_total)
    if fails:
        print('NOT ALL PASSED: %d of %s failed' % (len(fails), summary))
        return 1
    print('ALL PASSED: ' + summary)
    return 0


if __name__ == '__main__':
    sys.exit(main())
