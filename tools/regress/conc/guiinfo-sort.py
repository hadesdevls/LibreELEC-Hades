#!/usr/bin/env python3
# Sorts a run of guiinfo_bench (guiinfo.sh race, windows or shared): the reports of ThreadSanitizer by the race they show,
# read from the functions of the bench in the stacks of their two accesses (not in where the memory was allocated or
# a thread created), and the BENCH lines. One verdict line per check:
#   REGRESS-ITEM conc/guiinfo-<check>: PASSED|FAILED|NOT-RUN | <detail>
# and the last line REGRESS-GUIINFO PASSED|FAILED.
#   guiinfo-sort.py <run dir>
import glob, os, re, sys

R = sys.argv[1]
bench = open(os.path.join(R, 'bench.log'), errors='replace').read()

# the mode of the run: the playing item (race), the interface (windows) or the state it shares (shared)
WINDOWS = re.search(r'^BENCH mode windows$', bench, re.M) is not None
SHARED = re.search(r'^BENCH mode shared$', bench, re.M) is not None

# what each function of the bench does (guiinfo_bench.cpp)
ITEM_WRITERS = ('GuiChangeItem', 'GuiProcessMessages', 'OtherThreadChangeItem')
APPLICATION = ('GuiChangeItem', 'GuiChangeStreams', 'GuiChangeSlide', 'GuiReadLabels', 'GuiProcessMessages')
BENCH_FUNCS = APPLICATION + ('OtherThreadChangeItem', 'AddonReadLabels', 'RpcCopyTags', 'JobIsPlaying')
# the windows mode: the application's changes, and each reader with the race it shows
WIN_APPLICATION = ('GuiChangeItem', 'GuiChangeWindows', 'GuiEvaluateCondition', 'GuiProcessMessages')
WIN_READERS = (('AddonReadWindows', 'windows'), ('JobControlVisible', 'control'), ('RpcReadListItem', 'listitem'),
               ('JobCondition', 'infobool'))
if WINDOWS:
    BENCH_FUNCS = WIN_APPLICATION + tuple(f for f, _ in WIN_READERS) + ('PythonReadWindow',)
# the shared mode: the application's changes and walk, and the other threads
SHARED_APPLICATION = ('GuiUpdateFps', 'GuiTypeEdit', 'GuiChangeSkin', 'GuiTimers', 'GuiReadShared',
                      'GuiProcessMessages')
if SHARED:
    BENCH_FUNCS = SHARED_APPLICATION + ('ProvidersWriter', 'ProvidersRead', 'FpsRead', 'SkinRead', 'EditGetText',
                                        'TimersRead', 'IncludesRead', 'PythonReadWindow')

ACCESS = re.compile(r'^  (Atomic (read|write)|Read|Write|Previous (atomic )?(read|write))\b.* by (main thread|thread T\d+)')


def sides(report):
    # the functions of the bench in the stacks of the accesses of a report
    found, keep = set(), False
    for line in report.split('\n'):
        if re.match(r'^  \S', line):
            keep = bool(ACCESS.match(line))
        elif keep:
            for f in BENCH_FUNCS:
                # a frame of the bench: "#5 GuiChangeItem <file>" (ThreadSanitizer gives no namespace or arguments)
                if re.search(r'#\d+ (\(anonymous namespace\)::)?' + f + r'[(\s]', line):
                    found.add(f)
    return found


def race_of(s):
    if SHARED:
        # the list of providers: changed by the writer, or taken again by the application's thread, while
        # another thread walks it (or calls a provider of it that its owner has destroyed)
        if 'ProvidersWriter' in s or ('ProvidersRead' in s and 'GuiReadShared' in s):
            return 'providers'
        if 'FpsRead' in s and 'GuiUpdateFps' in s:
            return 'fps'
        if 'SkinRead' in s and 'GuiChangeSkin' in s:
            return 'skin'
        if 'EditGetText' in s and 'GuiTypeEdit' in s:
            return 'edit'
        if 'TimersRead' in s and s & {'GuiTimers', 'GuiChangeSkin'}:
            return 'timers'
        if 'IncludesRead' in s and 'GuiChangeSkin' in s:
            return 'includes'
        return 'other'
    if WINDOWS:
        for reader, race in WIN_READERS:
            if reader in s and s & set(WIN_APPLICATION):
                return race
        return 'other'
    if 'AddonReadLabels' in s:
        if 'GuiChangeStreams' in s:
            return 'streams'
        if 'GuiChangeSlide' in s:
            return 'slide'
        if s & set(ITEM_WRITERS):
            return 'labels'
    if 'RpcCopyTags' in s and s & set(ITEM_WRITERS):
        return 'tags'
    if 'JobIsPlaying' in s and s & set(ITEM_WRITERS):
        return 'isplaying'
    if 'OtherThreadChangeItem' in s and s & set(APPLICATION):
        return 'writers'
    return 'other'


reports, deadly = [], []
for path in sorted(glob.glob(os.path.join(R, 'race.*'))):
    text = open(path, errors='replace').read()
    for block in text.split('==================\n'):
        if block.startswith('WARNING: ThreadSanitizer:'):
            reports.append(block)
    # a signal that ended the bench (ThreadSanitizer's own report of it, with the function it came in)
    for m in re.finditer(r'^==\d+==ERROR: ThreadSanitizer: (\S+)', text, re.M):
        frame = re.search(r'^    #\d+ (?!pthread_|__)(\S+)', text[m.end():], re.M)
        deadly.append('%s in %s' % (m.group(1), frame.group(1) if frame else '?'))

counts, details = {}, {}
for rep in reports:
    kind = rep.split('\n', 1)[0].replace('WARNING: ThreadSanitizer: ', '').split(' (pid')[0]
    s = sides(rep)
    race = race_of(s)
    m = re.search(r'^SUMMARY: ThreadSanitizer: (.*)$', rep, re.M)
    summary = m.group(1) if m else kind
    counts[race] = counts.get(race, 0) + 1
    details.setdefault(race, []).append(summary)
    print('REPORT %s | %s | %s | %s' % (race, kind, ','.join(sorted(s)) or '-', summary))

if SHARED:
    m = re.search(r'^BENCH rounds shared=(\d+) changes=(\d+) walks=(\d+) fps=(\d+) skin=(\d+) edit=(\d+) '
                  r'timers=(\d+) includes=(\d+)$', bench, re.M)
    rounds = dict(zip(('shared', 'changes', 'walks', 'fps', 'skin', 'edit', 'timers', 'includes'),
                      map(int, m.groups()))) if m else {}
elif WINDOWS:
    m = re.search(r'^BENCH rounds win=(\d+) addon=(\d+) control=(\d+) listitem=(\d+) condition=(\d+)$', bench, re.M)
    rounds = dict(zip(('win', 'addon', 'control', 'listitem', 'condition'), map(int, m.groups()))) if m else {}
else:
    m = re.search(r'^BENCH rounds gui=(\d+) addon=(\d+) rpc=(\d+) other=(\d+) job=(\d+)$', bench, re.M)
    rounds = dict(zip(('gui', 'addon', 'rpc', 'other', 'job'), map(int, m.groups()))) if m else {}
ended = re.search(r'^BENCH end$', bench, re.M) is not None
status = re.search(r'^EXIT (\d+)$', open(os.path.join(R, 'exit.txt')).read(), re.M) \
    if os.path.exists(os.path.join(R, 'exit.txt')) else None
lives = ended and status is not None and status.group(1) == '0'
if lives:
    why = 'the bench ended, exit 0'
else:
    hang = re.search(r'^BENCH hang \| (.*)$', bench, re.M)
    why = 'the bench did not end: %s, exit %s' % ('; '.join(deadly + ([hang.group(1)] if hang else []))
                                                   or 'no BENCH end line',
                                                   status.group(1) if status else 'not recorded')
    if deadly:
        why += " (ThreadSanitizer's, as TSAN_OPTIONS asks: exitcode=0)"

ok = True


def item(name, verdict, detail):
    global ok
    if verdict != 'PASSED':
        ok = False
    print('REGRESS-ITEM conc/guiinfo-%s: %s | %s' % (name, verdict, detail))


# the races: (check, the threads whose rounds it needs, what it is)
RACES = [
    ('labels', ('addon', 'gui'), "an add-on's labels while the item changes"),
    ('tags', ('rpc', 'gui'), "a copy of the item's tags (JSON-RPC, Player.getVideoInfoTag()) while it changes"),
    ('isplaying', ('job', 'gui'), "ListItem.IsPlaying on a job's thread while the item changes"),
    ('writers', ('other', 'gui'), 'the item changed by another thread while the application reads or changes it'),
    ('streams', ('addon', 'gui'), "an add-on's stream labels while the streams change"),
    ('slide', ('addon', 'gui'), "an add-on's slide show labels while the slide changes"),
]
if WINDOWS:
    RACES = [
        ('windows', ('addon', 'win'), "an add-on's window labels while the windows change and one is deleted"),
        ('control', ('control', 'win'), "a control's visibility read on a job's thread while it changes"),
        ('listitem', ('listitem', 'win'), 'the focused list item read for JSON-RPC while it changes'),
        ('infobool', ('condition', 'win'), "a condition evaluated on a job's thread while the application does"),
    ]
if SHARED:
    RACES = [
        ('providers', ('changes', 'walks', 'shared'),
         "the info providers walked by another thread and the application's while a provider is registered, "
         "unregistered and destroyed"),
        ('fps', ('fps', 'shared'), "System.FPS read on another thread while the application's thread sets it"),
        ('skin', ('skin', 'shared'), "the skin copied on another thread while the application's thread replaces it"),
        ('edit', ('edit', 'shared'), "an edit control's text got by a script while the application's thread changes it"),
        ('timers', ('timers', 'shared'),
         "the skin's timer read by an add-on's info while the application's thread starts, stops and processes it, "
         "and replaces the skin"),
        ('includes', ('includes', 'shared'),
         "the skin's includes resolved for a script's control while the application's thread loads them again"),
    ]
# the text of the edit control: every one a script got is one of those set, or empty (a torn read gives another)
edit_invalid = None
includes_invalid = None
if SHARED:
    m = re.search(r'^BENCH editvalues reads=(\d+) invalid=(\d+)$', bench, re.M)
    edit_invalid = int(m.group(2)) if m else None
    m = re.search(r'^BENCH includevalues reads=(\d+) invalid=(\d+)$', bench, re.M)
    includes_invalid = int(m.group(2)) if m else None
for name, needs, what in RACES:
    n = counts.get(name, 0)
    if not lives:
        item(name, 'FAILED', '%s; %d reports' % (why, n))
    elif name == 'edit' and edit_invalid:
        item(name, 'FAILED', '%s: %d reports, %d texts that were never set' % (what, n, edit_invalid))
    elif name == 'includes' and includes_invalid:
        item(name, 'FAILED', "%s: %d reports, %d images that are not the skin's" % (what, n, includes_invalid))
    elif n:
        item(name, 'FAILED', '%s: %d reports, e.g. %s' % (what, n, details[name][0]))
    elif not rounds or min(rounds.get(k, 0) for k in needs) == 0:
        item(name, 'NOT-RUN', '%s: rounds %s' % (what, rounds or 'not printed'))
    else:
        item(name, 'PASSED', '%s: no report (%s)' % (what, ', '.join('%s %d' % (k, rounds[k]) for k in needs)))

n = counts.get('other', 0)
item('other', 'FAILED' if n or not lives else 'PASSED',
     'reports of no race of this bench: %d%s' % (n, (', e.g. ' + details['other'][0]) if n else ''))

if SHARED:
    pass
elif WINDOWS:
    m = re.search(r'^BENCH winvalues reads=(\d+) invalid=(\d+)$', bench, re.M)
    if not m:
        item('winvalues', 'FAILED', 'no BENCH winvalues line')
    elif int(m.group(1)) == 0:
        item('winvalues', 'NOT-RUN', 'no window label read')
    else:
        item('winvalues', 'PASSED' if m.group(2) == '0' else 'FAILED',
             'window labels and list items read: %s, not a value set (nor empty): %s' % m.groups())
else:
    m = re.search(r'^BENCH values titles=(\d+) invalid=(\d+)$', bench, re.M)
    if not m:
        item('values', 'FAILED', 'no BENCH values line')
    elif int(m.group(1)) == 0:
        item('values', 'NOT-RUN', 'the add-on read no title')
    else:
        item('values', 'PASSED' if m.group(2) == '0' else 'FAILED',
             'titles read by the add-on: %s, not one of the titles set: %s' % m.groups())

for name in (('busy', 'script') if SHARED else ('gil', 'exit') if WINDOWS else ('applied', 'order')):
    m = re.search(r'^BENCH %s (PASSED|FAILED|NOT-RUN) \| (.*)$' % name, bench, re.M)
    if m:
        item(name, m.group(1), m.group(2))
    else:
        item(name, 'FAILED', 'no BENCH %s line' % name)

item('lives', 'PASSED' if lives else 'FAILED', why)
print('REGRESS-GUIINFO %s' % ('PASSED' if ok else 'FAILED'))
