# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2027 LibreELEC Hades
#
# tracks_cache_check.py <t> <dir> (3.1.1, #51): a film of many tracks over a network, in real time (tracks_cache_test.cpp),
# four at once, and what each may take:
#  - usual: two sounds and subtitles that lie with the picture: nothing is let go, and it is read as it was;
#  - dubs-slow: eight languages and subtitles that lie apart, from a server that is not fast: with every track read, each
#    sample of each was a move (1137 to 1157 of them), the film stood still once or twice (5 to 6 s) and a jump took 5 to 6 s;
#  - change: the same with another language and other subtitles chosen in the middle;
#  - words-8-9: eight subtitle tracks that lie apart (417 moves, and 1180 MB from the source for 234 MB of film).
# asked: what FFmpeg took from the cache; with its buffer made as large as the tracks are apart, 20 to 26 GB
# (ffmpeg-9999-07). Prints FAIL lines and TRACKS-CACHE PASSED or FAILED last.
import os
import re
import subprocess
import sys

T, D = sys.argv[1], sys.argv[2]
MB = 1000000
# the tracks let go, and the most of each: seconds to start and of each jump, stops, moves and bytes of the source, bytes asked
MOST = {
    'usual': (0, 1.0, 1.2, 0, 8, 520 * MB, 260 * MB),
    'dubs-slow': (33, 4.8, 4.5, 0, 420, 800 * MB, 600 * MB),
    'change': (33, 2.2, 2.4, 0, 320, 1000 * MB, 620 * MB),
    'words-8-9': (7, 1.7, 1.7, 0, 300, 850 * MB, 600 * MB),
}
checks = fails = 0


def need(ok, text):
    global checks, fails
    checks += 1
    if not ok:
        fails += 1
        print('FAIL: ' + text)


os.makedirs(D, exist_ok=True)
runs = {}
for name in MOST:
    out = open(os.path.join(D, name + '.log'), 'w')
    runs[name] = subprocess.Popen([T, name], stdout=out, stderr=subprocess.STDOUT)
for name, run in runs.items():
    try:
        code = run.wait(timeout=200)
    except subprocess.TimeoutExpired:
        run.kill()
        code = run.wait()
    text = open(os.path.join(D, name + '.log')).read()
    values = dict(kv.split('=', 1) for line in re.findall(r'^(?:RESULT|TRACKS) (.*)$', text, re.M)
                  for kv in line.split() if '=' in kv)
    waits = [float(w) for w in (re.findall(r'^SEEKWAITS(.*)$', text, re.M) or [''])[0].split()]
    switches = [float(w) for w in re.findall(r'^SWITCH (\S+)', text, re.M)]
    if code != 0 or '\nDATA ok\n' not in text or not {'start', 'stalls', 'sourceseeks', 'link', 'asked', 'off'} <= set(values):
        need(False, '%s: played whole, each sample from its place (exit %d): %s' % (name, code, text[-200:].replace('\n', ' ')))
        continue
    off, start, wait, stops, seeks, link, asked = MOST[name]
    for what, got, most in (
            ('seconds to start', float(values['start']), start), ('seconds of a jump', max(waits), wait),
            ('stops', int(values['stalls']), stops), ('moves of the source', int(values['sourceseeks']), seeks),
            ('bytes from the source', int(values['link']), link), ('bytes that FFmpeg asked for', int(values['asked']), asked)):
        need(got <= most, '%s: %s: %s, at most %s' % (name, what, got, most))
    need(int(values['off']) == off, '%s: the tracks let go: %s, not %d' % (name, values['off'], off))
    need(len(waits) == (2 if name != 'usual' else len(waits)), '%s: its jumps: %d' % (name, len(waits)))
    if name == 'change':
        need(len(switches) == 3 and max(switches) < 0.3, 'change: a track that was chosen is there at once: %s s' % switches)
    print('%s: %s' % (name, ' '.join('%s=%s' % (k, values[k]) for k in
                                     ('start', 'stalls', 'stalled', 'seekwait', 'sourceseeks', 'link', 'asked', 'off'))))
print('TRACKS-CACHE %s: %d checks, %d failed' % ('FAILED' if fails else 'PASSED', checks, fails))
sys.exit(1 if fails else 0)
