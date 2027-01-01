#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""skin_walk_verdict.py <shots> <reference skin> [<skin> ...] : the verdict of skin_walk.sh.

Reads walk.out (walk.py), kodi.log, crashes, restarts and the screenshots of each skin. Prints a line for every
step that is not as it should be, the counts and SKINWALK-VERDICT PASSED|FAILED, and draws sheet-NN.jpg (the skins side
by side, for a person to look at) next to the folder. A step of the plan with no line is a failure: nothing passes by
default. What the reference does not do either (a window that needs a tuner) is said and is no failure of another skin.
SKINWALK-OBSERVED JSON records keep coverage and log counts separate from that comparison.
--self-test: a made-up walk passes, and each way of breaking it is found."""
import json
import re
import sys
from pathlib import Path


def observations(lines, logs, skins):
    """Count messages independently of the window comparison. A step marks a time, not a cause."""
    plan = next((row['plan'] for row in lines if 'plan' in row), [])
    opened = {(row['skin'], row['step']): row.get('open') for row in lines if 'step' in row}
    seen, counts = set(), {}
    for source, log in logs.items():
        if not log.strip():
            if source == 'kodi.log':
                yield dict(missing_log=source)
            continue
        skin, step = None, '<before>'
        last, last_delay = None, 0
        for number, line in enumerate(log.splitlines(), 1):
            previous, last = last, None
            message = re.search(r' (info|warning|error|fatal|critical) <[^>]+>: (.*)', line)
            if not message:
                continue
            level, text = message.groups()
            if level == 'info':
                mark = re.fullmatch(r'hades-walk(?:-phase)?: (skin\.\S+) (\S+)\s*', text)
                if mark:
                    skin, step = mark.groups()
                    seen.add((skin, step))
                continue
            repeat = re.fullmatch(r'Skipped (\d+) duplicate messages\.\.', text)
            if repeat and previous and previous['level'] == level:
                previous['repeated'] += int(repeat[1])
                if last_delay:
                    previous['delay_failures'] += int(repeat[1]) * last_delay
                continue

            write = re.search(r'\bsnd_pcm_writei\(-?\d+\)', text)
            delay = re.search(r'CAESinkALSA - (\d+) times .*could not tell its delay', text)
            if repeat:
                kind = 'unattributed repeats'
            elif write:
                kind = write[0] + (text[-6:] if text.endswith((' (PCM)', ' (RAW)')) else '')
            elif delay:
                kind = 'ALSA delay'
            elif re.search(r'ALSA|snd_pcm_|ActiveAE|AESink|AudioEngine|audio|passthrough', text, re.I):
                kind = 'audio'
            elif level == 'warning':
                continue
            else:
                kind = 'other'  # Keep every error, even without a recognizable audio prefix.
            key = source, skin, step, level, kind
            entry = counts.setdefault(key, dict(log=source, skin=skin, step=step, open=opened.get((skin, step)),
                                                level=level, kind=kind, lines=0, repeated=0, at=[]))
            entry['at'].append(number)
            if repeat:
                entry['repeated'] += int(repeat[1])
                continue
            entry['lines'] += 1
            last_delay = int(delay[1]) if delay else 0
            if last_delay:
                entry['delay_failures'] = entry.get('delay_failures', 0) + last_delay
            last = entry

    for skin in skins:
        writes = [r for r in counts.values() if r['skin'] == skin and r['kind'].startswith('snd_pcm_writei(')]
        yield dict(skin=skin, planned=len(plan), writes=sum(r['lines'] for r in writes),
                   write_repeats=sum(r['repeated'] for r in writes),
                   opened=sum(opened.get((skin, name)) is True for name in plan),
                   unopened=[name for name in plan if opened.get((skin, name)) is False],
                   missing=[name for name in plan if opened.get((skin, name)) is None],
                   unmarked=[name for name in ['<changing>', *plan, '<after>'] if (skin, name) not in seen])
    yield from counts.values()


def check_observations():
    plan = [dict(plan=['home', 'tv']), dict(skin='skin.a', step='home', open=True),
            dict(skin='skin.a', step='tv', open=False), dict(skin='skin.b', step='home', open=True)]
    mark = 'x info <general>: hades-walk: skin.%s %s\n'
    phase = 'x info <general>: hades-walk-phase: skin.%s <%s>\n'
    error = 'x error <general>: CAESinkALSA - snd_pcm_writei(-32) Broken pipe (PCM)\n'
    repeat = 'y error <general>: Skipped 3 duplicate messages..\n'
    log = (error + phase % ('a', 'changing') + mark % ('a', 'home') + mark % ('a', 'tv') + error + repeat +
           phase % ('a', 'after') + phase % ('b', 'changing') + error + mark % ('b', 'home') + error +
           'x error <general>: no picture\n' + repeat + phase % ('b', 'after') + error)
    a, b, *events = observations(plan, {'kodi.log': log}, ['skin.a', 'skin.b'])
    writes = [(r['skin'], r['step'], r['open'], r['lines'], r['repeated']) for r in events
              if r['kind'] == 'snd_pcm_writei(-32) (PCM)']
    return ((a['writes'], a['write_repeats'], b['writes'], b['write_repeats']) == (1, 3, 3, 0) and
            a['unopened'] == ['tv'] and not a['unmarked'] and b['missing'] == b['unmarked'] == ['tv'] and
            writes == [(None, '<before>', None, 1, 0), ('skin.a', 'tv', False, 1, 3),
                       ('skin.b', '<changing>', None, 1, 0), ('skin.b', 'home', True, 1, 0),
                       ('skin.b', '<after>', None, 1, 0)] and
            [r['repeated'] for r in events if r['kind'] == 'other'] == [3])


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
    if not check_observations():
        wrong.append('log counts and unopened steps')
    print('SELF-TEST %s: %d cases%s' % ('FAILED' if wrong else 'PASSED', len(cases) + 1, ', wrong: %s' % wrong if wrong else ''))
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
    logs = {name: text(name) for name in ('kodi.old.log', 'kodi.log')}
    for row in observations(lines, logs, skins):
        print('SKINWALK-OBSERVED ' + json.dumps(row, separators=(',', ':')))
    count = [text(n).strip() for n in ('crashes', 'restarts')]
    if not all(c.isdigit() for c in count):
        print('SKINWALK-VERDICT FAILED | the VM did not say how Kodi ended (%s)' % count)
        return 1
    bad, said = judge(lines, ''.join(logs.values()), int(count[0]), int(count[1]), shots, skins)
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
