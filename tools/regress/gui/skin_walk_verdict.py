#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""skin_walk_verdict.py <shots> <reference skin> [<skin> ...] : the verdict of skin_walk.sh.

Reads walk.out (walk.py), kodi.log, crashes, restarts and the screenshots of each skin. Prints a line for every
step that is not as it should be, the counts and SKINWALK-VERDICT PASSED|FAILED, and draws sheet-NN.jpg (the skins side
by side, for a person to look at) next to the folder. A step of the plan with no line is a failure: nothing passes by
default. What the reference does not do either (a window that needs a tuner) is said and is no failure of another skin.
--self-test: a made-up walk passes, and each way of breaking it is found."""
import json
import re
import sys
from pathlib import Path


def errors_by_step(log):
    """The texts of the error lines of kodi.log under the step in which they were written, without what changes."""
    found, key = {}, None
    for line in log.splitlines():
        mark = re.search(r'hades-walk: (skin\.\S+) (\S+)\s*$', line)
        if mark:
            key = mark.groups()
        elif key and re.search(r' (error|fatal|critical) <', line):
            text = re.sub(r'^.*? (?:error|fatal|critical) <[^>]*>: ?', '', line)
            found.setdefault(key, []).append(re.sub(r'0x[0-9a-fA-F]+|\d+', '#', text).strip())
    return found


def judge(lines, log, crashes, restarts, shots, skins):
    """What is wrong, and what is only said: two lists of texts."""
    bad, said = [], []
    plan = next((l for l in lines if 'plan' in l), None)
    if not plan or not plan['plan']:
        return ['walk.py wrote no plan'], said
    if not any(l.get('done') for l in lines):
        bad.append('walk.py did not end')
    bad += ['walk.py: ' + l['error'] for l in lines if 'error' in l]
    if crashes or restarts:
        bad.append('Kodi ended by itself: %s crash logs, %s restarts' % (crashes, restarts))
    library = next((l['library'] for l in lines if 'library' in l), {})
    if library.get('films', 0) < 4 or library.get('shows', 0) < 1 or library.get('songs', 0) < 3:
        bad.append('the library of the test is not whole: %s' % library)
    steps = {(l['skin'], l['step']): l for l in lines if 'step' in l}
    logged = errors_by_step(log)
    reference = skins[0]
    for skin in skins:
        change = next((l for l in lines if l.get('skin') == skin and 'ok' in l), None)
        if not change or not change['ok']:
            bad.append('%s: not changed to (%s)' % (skin, change and change.get('why')))
            continue
        for name in plan['plan']:
            step, base = steps.get((skin, name)), steps.get((reference, name))
            where = '%s %s: ' % (skin, name)
            if not step:
                bad.append(where + 'no line')
                continue
            mine = skin == reference
            if not step['open']:
                if not mine and base and base['open']:
                    bad.append(where + 'did not open')
                else:
                    said.append(where + 'did not open')
                continue
            colours, size = shots(skin, name)
            if size != (1920, 1080) or colours < (4 if name in plan['draw'] else 12):
                bad.append(where + 'its picture is %s with %d colours' % (size, colours))
            if name not in plan['draw']:
                for key, text in (('lost', 'presses without a focused control'), ('left', 'presses that left it')):
                    if step[key] > (base[key] if base and base['open'] and not mine else 0):
                        (said if mine else bad).append(where + '%d %s' % (step[key], text))
                if not step['focus'] and (mine or base['focus']):
                    (said if mine else bad).append(where + 'opened with no focused control')
                if name not in plan['stay'] and not step['back']:
                    (said if mine or not base['back'] else bad).append(where + 'Back does not close it')
                elif not mine and base['back'] and step['back'] > base['back']:
                    bad.append(where + 'Back closes it after %d presses, not %d' % (step['back'], base['back']))
            for text in dict.fromkeys(logged.get((skin, name), [])):
                if mine:
                    said.append(where + 'kodi.log: ' + text[:150])
                elif not any(text in t for (s, _), t in logged.items() if s == reference):
                    bad.append(where + 'kodi.log: ' + text[:150])
    return bad, said


def self_test():
    def walk():
        lines = [dict(plan=['home', 'ok', 'bar'], draw=['bar'], stay=['home']), dict(library=dict(films=4, shows=1, songs=3))]
        for skin in 'skin.a', 'skin.b':
            lines += [dict(skin=skin, ok=True)]
            lines += [dict(skin=skin, step=s, open=True, focus='5', keys=['5'], lost=0, left=0, back=0 if s == 'home' else 1)
                      for s in ('home', 'ok', 'bar')]
        return lines + [dict(done=True)]

    def last(lines, name):
        return [l for l in lines if l.get('step') == name][-1]

    def run(lines, log='', crashes=0, restarts=0, shot=(50, (1920, 1080))):
        return judge(lines, log, crashes, restarts, lambda *_: shot, ['skin.a', 'skin.b'])[0]

    mark = 'x info <general>: hades-walk: skin.%s ok\nx error <general>: %s\n'
    cases = {'as it is': (walk(), {}, False),
             'the same error in both': (walk(), dict(log=mark % ('a', 'No 12') + mark % ('b', 'No 77')), False),
             'an error of its own': (walk(), dict(log=mark % ('b', 'No 12')), True),
             'a crash': (walk(), dict(crashes=1), True), 'a restart': (walk(), dict(restarts=1), True),
             'a blank picture': (walk(), dict(shot=(1, (1920, 1080))), True),
             'a small picture': (walk(), dict(shot=(50, (640, 480))), True)}
    for key, value in (('open', False), ('focus', ''), ('lost', 1), ('left', 1), ('back', 0), ('back', 2)):
        lines = walk()
        last(lines, 'ok')[key] = value
        cases['%s %s' % (key, value)] = (lines, {}, True)
    lines = walk()
    for l in lines:
        if l.get('step') == 'ok':
            l['open'] = False
    cases['neither opens it'] = (lines, {}, False)
    lines = walk()
    lines.remove(last(lines, 'bar'))
    cases['a step missing'] = (lines, {}, True)
    cases['not ended'] = (walk()[:-1], {}, True)
    cases['no plan'] = (walk()[1:], {}, True)
    cases['an empty library'] = ([l for l in walk() if 'library' not in l], {}, True)
    lines = walk()
    [l for l in lines if 'ok' in l][-1]['ok'] = False
    cases['the skin not kept'] = (lines, {}, True)
    wrong = [n for n, (lines, more, want) in cases.items() if bool(run(lines, **more)) != want]
    print('SELF-TEST %s: %d cases%s' % ('FAILED' if wrong else 'PASSED', len(cases), ', wrong: %s' % wrong if wrong else ''))
    return 1 if wrong else 0


def main():
    from PIL import Image, ImageDraw
    folder, skins = Path(sys.argv[1]), sys.argv[2:]

    def text(name):
        path = folder / name
        return path.read_text(encoding='utf-8', errors='replace') if path.is_file() else ''

    def picture(skin, name):
        try:
            return Image.open(folder / skin / (name + '.png')).convert('RGB')
        except OSError:
            return None

    def shots(skin, name):
        image = picture(skin, name)
        if image is None:
            return 0, None
        small = image.resize((192, 108)).tobytes()
        return len({small[i:i + 3] for i in range(0, len(small), 3)}), image.size

    lines = [json.loads(l) for l in text('walk.out').splitlines() if l.startswith('{')]
    count = [text(n).strip() for n in ('crashes', 'restarts')]
    if not all(c.isdigit() for c in count):
        print('SKINWALK-VERDICT FAILED | the VM did not say how Kodi ended (%s)' % count)
        return 1
    bad, said = judge(lines, text('kodi.old.log') + text('kodi.log'), int(count[0]), int(count[1]), shots, skins)
    names = next((l['plan'] for l in lines if 'plan' in l), [])
    for number, start in enumerate(range(0, len(names), 4), 1):
        sheet = Image.new('RGB', (len(skins) * 960, 4 * 564), (32, 32, 32))
        draw = ImageDraw.Draw(sheet)
        for row, name in enumerate(names[start:start + 4]):
            for column, skin in enumerate(skins):
                draw.text((column * 960 + 8, row * 564 + 2), '%s   %s' % (name, skin), fill=(255, 255, 255), font_size=18)
                image = picture(skin, name)
                if image is not None:
                    sheet.paste(image.resize((960, 540)), (column * 960, row * 564 + 24))
        sheet.save(folder.parent / ('sheet-%02d.jpg' % number), quality=90)
    for line in said:
        print('SKINWALK-SAID ' + line)
    for line in bad:
        print('SKINWALK-FAILED ' + line)
    print('SKINWALK-VERDICT %s | %d steps in %d skins, %d wrong, %d said' %
          ('FAILED' if bad else 'PASSED', len(names), len(skins), len(bad), len(said)))
    return 1 if bad else 0


sys.exit(self_test() if sys.argv[1:] == ['--self-test'] else main())
