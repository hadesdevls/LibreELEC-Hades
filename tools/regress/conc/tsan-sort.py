#!/usr/bin/env python3
# Sorts the reports of ThreadSanitizer of a run of cq.sh: each report gets the scenario it came in (the MARK lines of
# drive.log: the size of each report file at the end of each scenario) and the race it belongs to, by the functions of
# its stacks and its location. Prints one line per report, a table, and one verdict line per check:
#   REGRESS-ITEM conc/<race>-<scenario>: PASSED|FAILED|NOT-RUN | <detail>
# PASSED: the scenario ran and gave no report of that race. FAILED: a report of that race, or Kodi died in that
# scenario. NOT-RUN: the scenario did not do what it is for (no art was changed, no round of the add-on's thread, the
# case never happened). Two more items: conc/playlist-window-videoplaylist, the number of entries that the playlist
# window shows after each change of the playlist against the playlist's, and conc/kodi-lives, which fails when Kodi
# died anywhere. The last line is REGRESS-CONC PASSED|FAILED.
#   tsan-sort.py <run dir>
import collections, glob, gzip, os, re, sys

R = sys.argv[1]
marks = []  # (scenario, {file: size})
drive = open(os.path.join(R, 'drive.log'), errors='replace').read()
for line in drive.split('\n'):
    if line.startswith('MARK '):
        parts = line.split()
        marks.append((parts[1], dict(p.split('=', 1) for p in parts[2:] if '=' in p)))


def off_main(text, pattern):
    # a stack of the report, of an access or of a mutex, made by a thread other than the main one, with that function
    for block in re.split(r'\n(?=  \S)', text):
        head = block.split('\n', 1)[0]
        if re.search(r' by thread T\d+', head) and re.search(pattern, block):
            return True
    return False


def player_item(text):
    # a change of the subtitles (or a notification) of another thread reading the item while it is replaced
    return (re.search(r'CVideoPlayer::(SetSubtitleVisible|PlaylistTypeHint|NotifyAudioUpdate|NotifyVideoUpdate|'
                      r'NotifySubtitleUpdate)', text) and
            re.search(r'CGUIListItem::GetProperty|CFileItem::operator=|CGUIListItem::operator=', text))


RACES = [
    # (race, test of the text of a report)
    ('playlist-dir', lambda t: re.search(r'CPlaylistDirectory::GetDirectory|XBMCAddon::xbmcvfs::listdir', t)),
    ('playlist-guiinfo', lambda t: re.search(r'(CVideoGUIInfo|CMusicGUIInfo)::GetPlaylistInfo', t)),
    ('playlist-artjob', lambda t: re.search(r'CSetArtJob|CApplication::UpdateCurrentPlayArt', t)),
    ('player-item', player_item),
    ('player-destroy', lambda t: off_main(t, r'CVideoPlayer::~CVideoPlayer')),
    ('settings-logger', lambda t: re.search(r"Location is global '[^']*s_logger", t)),
]
# the scenario of each check, and what shows that the scenario did its work
CHECKS = [
    ('settings-logger', 'startup', lambda: 'CHECK kodi.bin in the guest WANTED' in drive),
    ('playlist-artjob', 'musicart', lambda: re.search(r'^STEP chose (No art|Local art)', drive, re.M)),
    ('playlist-guiinfo', 'musicart', lambda: count_of('loop-m') > 0),
    ('playlist-dir', 'musicart', lambda: count_of('loop-m') > 0),
    ('playlist-dir', 'videoplaylist', lambda: count_of('loop-v') > 0),
    ('playlist-guiinfo', 'videoplaylist', lambda: count_of('loop-v') > 0),
    ('player-item', 'mitem', lambda: count_of('sub-m') > 0),
    ('player-destroy', 'stop', lambda: logged('another thread still holds the player') +
     logged('timed out waiting for renderer to uninit') > 0),
]


G = os.path.join(R, 'out', 'guest')


def count_of(name):
    # what the add-ons' threads of the guest wrote (/storage/sv), the first number
    try:
        text = open(os.path.join(G, 'sv', name + '.txt'), errors='replace').read()
    except OSError:
        return 0
    m = re.match(r'\s*(\d+)', text)
    return int(m.group(1)) if m else 0


LOG = ''
for n in ('kodi.old.log.gz', 'kodi.log.gz'):
    try:
        LOG += gzip.open(os.path.join(G, n), 'rt', errors='replace').read()
    except OSError:
        pass


def logged(what):
    # kodi.log of the run (the messages counted are only written at a stop)
    return sum(1 for l in LOG.split('\n') if what in l)


def scenario_at(name, pos):
    for sname, sizes in marks:
        if name in sizes and pos < int(sizes[name]):
            return sname
    return 'after-end'


table = collections.Counter()
lines = []
deaths = []  # (scenario, what)
files = sorted(glob.glob(os.path.join(G, 'tsan', 'race.*')))
for path in files:
    name = os.path.basename(path)
    data = open(path, 'rb').read().decode('utf-8', 'replace')
    for m in re.finditer(r'={18}\n(WARNING: ThreadSanitizer: .*?)\n={18}', data, re.S):
        text = m.group(1)
        scenario = scenario_at(name, m.start())
        races = [r for r, test in RACES if test(text)] or ['other']
        summary = re.search(r'SUMMARY: ThreadSanitizer: (.*)', text)
        summary = re.sub(r'/[^ ]*/src/', '', summary.group(1).strip() if summary else text.split('\n')[0])
        frames = re.findall(r'#\d+ (\S+)', text)
        for r in races:
            table[(scenario, r)] += 1
        lines.append('TSAN %-14s %-28s %s | %s' % (scenario, ','.join(races), summary[:160],
                                                   ' < '.join(f.split('(')[0] for f in frames[:4])[:200]))
    for m in re.finditer(r'==\d+==ERROR: ThreadSanitizer: ([^\n]*)', data):
        deaths.append((scenario_at(name, m.start()), '%s: %s' % (name, m.group(1)[:120])))
# a Kodi started again (another report file) after one that died without a word of ThreadSanitizer
first = {}
for sname, sizes in marks:
    for f in sizes:
        first.setdefault(f, sname)
order = sorted(first, key=lambda f: [s for s, _ in marks].index(first[f]))
for f in order[1:]:
    if not any(first[f] == s for s, _ in deaths):
        deaths.append((first[f], '%s: a new Kodi (the one before ended)' % f))
for l in lines:
    print(l)
print('== reports by scenario and race')
for (s, r), n in sorted(table.items()):
    print('%-14s %-18s %d' % (s, r, n))
for s, what in deaths:
    print('== Kodi died in %s: %s' % (s, what))
print('== the player let go of while another thread held it: %d kept and destroyed later (%d), %d renderer timeouts'
      % (logged('another thread still holds the player'), logged('let go of by the other thread: destroyed'),
         logged('timed out waiting for renderer to uninit')))
ok = True
for race, scenario, ran in CHECKS:
    n = table[(scenario, race)]
    timeouts = logged('timed out waiting for renderer to uninit') if race == 'player-destroy' else 0
    died = [w for s, w in deaths if s == scenario]
    if n or timeouts or died:
        verdict = 'FAILED'
    elif not ran():
        verdict = 'NOT-RUN'
    else:
        verdict = 'PASSED'
    ok = ok and verdict == 'PASSED'
    detail = '%d report(s)' % n
    if race == 'player-destroy':
        detail += ', %d renderer timeout(s), %d player(s) kept for the application thread' % (
            timeouts, logged('another thread still holds the player'))
    if died:
        detail += ', Kodi died: ' + '; '.join(died)
    print('REGRESS-ITEM conc/%s-%s: %s | %s' % (race, scenario, verdict, detail))
# the playlist window (no race: what it lists on the main thread): after each change of the playlist in videoplaylist,
# the number of entries it shows against the playlist's (the WINDOW lines of cq.py)
rows = re.findall(r'^WINDOW (\d+) length=(\S+) shown=(\S+) active=(\S+)$', drive, re.M)
read = [(l, s) for i, l, s, a in rows if a == 'True' and l.isdigit() and s.isdigit()]
wrong = [(l, s) for l, s in read if l != s]
died = [w for s, w in deaths if s == 'videoplaylist']
if wrong or died:
    verdict = 'FAILED'
elif len(read) < 6 or len(set(l for l, s in read)) < 2:
    verdict = 'NOT-RUN'
else:
    verdict = 'PASSED'
ok = ok and verdict == 'PASSED'
print('REGRESS-ITEM conc/playlist-window-videoplaylist: %s | %d change(s) read with the window shown (of %d), %d with '
      'another number of entries than the playlist (%s), playlist lengths %s'
      % (verdict, len(read), len(rows), len(wrong), ' '.join('%s/%s' % w for w in wrong) or '-',
         ','.join(sorted(set(l for l, s in read))) or '-'))
print('REGRESS-ITEM conc/kodi-lives: %s | %s' % ('FAILED' if deaths else 'PASSED',
                                                 '; '.join('%s in %s' % (w, s) for s, w in deaths) or 'one Kodi'))
ok = ok and not deaths
print('REGRESS-CONC %s | %d report(s) in all, %d of no race checked here'
      % ('PASSED' if ok else 'FAILED', len(lines), sum(n for (s, r), n in table.items() if r == 'other')))
sys.exit(0 if ok else 1)
