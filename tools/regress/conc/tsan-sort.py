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


def both_accesses(text, first, second):
    # Do not match thread creation, mutex stacks or a mention further
    # down the same stack. The two accesses must be in different stacks.
    if not text.startswith('WARNING: ThreadSanitizer: data race'):
        return False
    accesses = [b for b in re.split(r'\n(?=  \S)', text)
                if re.match(r'  (previous )?(atomic )?(read|write) of size ', b, re.I)]
    return any(i != j and re.search(first, a) and re.search(second, b)
               for i, a in enumerate(accesses) for j, b in enumerate(accesses))


def stream_stats(text):
    return both_accesses(text, r'CEngineStats::(Add|Remove)Stream\b',
                         r'CEngineStats::(GetDelay|GetClockDelay|GetSyncInfo|GetCacheTime|SetFollowsClock|UpdateStream)\b')


def hdr_output(text):
    return both_accesses(text, r'::ResetOutputDepth\b',
                         r'::(LookForHdrLock|HdrMoreBitsWentOut|LookForLinkAgain|RelinkDecide)\b')


def closing_view(text):
    return (text.startswith('WARNING: ThreadSanitizer: data race') and '::GetVideoRect(' in text and
            re.search(r'CVideoPlayer::(AttachPlayedVideo|UpdateFileItemStreamDetails|NotifyVideoUpdate)\b', text))


def stack_progress(text):
    return both_accesses(text,
                         r'CApplicationStackHelper::(GetPlayback|IsPlayingRegularStack|IsPlayingResolvedDiscStack)\b',
                         r'CApplicationStackHelper::Clear\b')


def fullscreen_video(text):
    return both_accesses(text, r'CGraphicContext::SetFullScreenVideo\b',
                         r'CGraphicContext::IsFullScreenVideo\b')


def playback_state(text):
    return (both_accesses(text, r'CVideoPlayer::(HasVideo|HasAudio)\b',
                          r'CVideoPlayer::(OpenVideoStream|OpenAudioStream|CloseFile|CloseStream)\b') or
            both_accesses(text, r'CVideoPlayer::CanSeek\b', r'::(Clear|Prepare|UpdateClosingItem)\b') or
            both_accesses(text, r'CVideoPlayer::CloseFile\b', r'CVideoPlayer::PlayLoop\b'))


def queue_size(text):
    return both_accesses(text, r'CDVDMessageQueue::GetDataSize\b',
                         r'CDVDMessageQueue::(Get|Put|Init|End|Flush)\b')


def read_deadline(text):
    return both_accesses(text, r'CDVDDemuxFFmpeg::Abort\b',
                         r'CDVDDemuxFFmpeg::(Aborted|ReadInternal|InputReadBegins|InputReadEnded)\b')


def timeline(text):
    return both_accesses(text, r'::Get(Chapters|Cuts|EditList|SceneMarkers|Bookmarks)\b',
                         r'::(SetChapters|SetCuts|SetEditList|SetSceneMarkers|SetBookmarks|Reset)\b')


def subtitle_choice(text):
    return both_accesses(text, r'CVideoPlayerVideo::(EnableSubtitle|SetSubtitleDelay|GetSubtitleDelay|IsSubtitleEnabled)\b',
                         r'CVideoPlayer(Video)?::(EnableSubtitle|SetSubtitleDelay|DeliverFoundSubtitles)\b')


def stream_index(text):
    query = r'CApplicationPlayer::(ReadStream|ChangeStream|GetAudioStream|GetVideoStream|GetSubtitle|SetAudioStream|SetVideoStream|SetSubtitle|SetSubtitleVisible)\b'
    return both_accesses(text, query, query) or both_accesses(
        text, query, r'CApplicationPlayer::(OpenFile|InvalidateStreams|LetGoOfPlayer)\b')


def renderer_settings(text):
    return both_accesses(text, r'::(SetVideoSettings|SetViewMode|ApplyPendingSettings)\b',
                         r'::(Render|RenderSinglePass|CheckVideoParameters|UpdateVideoFilter|RenderUpdate|DrawFrame)\b')


RACES = [
    ('audio-finish', lambda t: both_accesses(t, r'PAPlayer::(TakeOpensNoMore|ProcessStreams|OpenFile)\b',
                                              r'PAPlayer::(IsPlaying|PlayLoop|ProcessStreams|OpenFile)\b')),
    ('video-finish', lambda t: both_accesses(t, r'CVideoPlayer::CloseFile\b',
                                              r'CVideoPlayer::(TakeOpensNoMore|OnExit|UpdateClosingItem)\b')),
    ('stream-index', stream_index),
    ('renderer-settings', renderer_settings),
    ('renderer-flush', lambda t: both_accesses(t, r'CRenderManager::Flush\b',
                                                r'CRenderManager::(DeleteRenderer|CreateRenderer)\b')),
    ('render-gui', lambda t: both_accesses(t, r'CRenderManager::(FrameMove|WaitForBuffer)\b',
                                            r'CRenderManager::(Configure|UnInit|PreInit|WaitForBuffer)\b')),
    ('playback-state', playback_state),
    ('queue-size', queue_size),
    ('read-deadline', read_deadline),
    ('timeline', timeline),
    ('subtitle-choice', subtitle_choice),
    ('closing-view', closing_view),
    ('stack-progress', stack_progress),
    ('fullscreen-video', fullscreen_video),
    ('stream-stats', stream_stats),
    ('hdr-output', hdr_output),
    # (race, test of the text of a report)
    ('playlist-dir', lambda t: re.search(r'CPlaylistDirectory::GetDirectory|XBMCAddon::xbmcvfs::listdir', t)),
    ('playlist-guiinfo', lambda t: re.search(r'(CVideoGUIInfo|CMusicGUIInfo)::GetPlaylistInfo', t)),
    ('playlist-artjob', lambda t: re.search(r'CSetArtJob|CApplication::UpdateCurrentPlayArt', t)),
    ('player-item', player_item),
    ('player-destroy', lambda t: off_main(t, r'CVideoPlayer::~CVideoPlayer')),
    ('settings-logger', lambda t: re.search(r"Location is global '[^']*s_logger", t)),
]


def changed_video():
    return len(re.findall(r"^STEP open [0-9]+ .*'result': 'OK'", drive, re.M)) >= 2 and count_of('sub-m') > 0


def sought_while_stopping():
    # A scenario marker alone also appears for a skipped scenario.
    return ('STEP hold-h ended True True' in drive.splitlines() and
            'SKIP stop' not in drive.splitlines() and
            count_of('hold-h') > 0 and count_of('seek-rpc') > 0 and
            logged('CVideoPlayer::OnExit()') >= 48)


# the scenario of each check, and what shows that the scenario did its work
CHECKS = [
    # Playback crosses scenario boundaries. Check every report in the run.
    ('audio-finish', 'all', lambda: re.search(r"^STEP play .*'result': 'OK'", drive, re.M) and
     re.search(r"^STEP stop .*'result': 'OK'", drive, re.M)),
    ('video-finish', 'all', changed_video),
    ('stream-index', 'all', changed_video),
    ('renderer-settings', 'all', changed_video),
    ('renderer-flush', 'all', changed_video),
    ('render-gui', 'all', changed_video),
    ('stream-stats', 'all', lambda: re.search(r"^STEP play .*'result': 'OK'", drive, re.M) and
     re.search(r'^STEP chose (No art|Local art)', drive, re.M)),
    ('closing-view', 'all', changed_video),
    ('stack-progress', 'all', sought_while_stopping),
    ('fullscreen-video', 'all', lambda: sought_while_stopping() and fullscreen_threads > 0),
    ('hdr-output', 'all', changed_video),
    ('playback-state', 'all', changed_video),
    ('queue-size', 'all', changed_video),
    ('read-deadline', 'all', changed_video),
    ('timeline', 'all', changed_video),
    ('subtitle-choice', 'all', changed_video),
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


LOG = current_log = ''
for n in ('kodi.old.log.gz', 'kodi.log.gz'):
    try:
        part = gzip.open(os.path.join(G, n), 'rt', errors='replace').read()
        LOG += part
        if n == 'kodi.log.gz':
            current_log = part
    except OSError:
        pass


def marked_openings():
    # Each bound counts complete log lines before/after the stop loop.
    # Only use the current log. A previous Kodi cannot supply the mark.
    bounds = [line for line in drive.splitlines() if line.startswith('COUNT stop-log-lines')]
    match = len(bounds) == 1 and re.fullmatch(r'COUNT stop-log-lines ([0-9]{1,10}) ([0-9]{1,10})', bounds[0])
    if not match:
        return 0
    start, end = map(int, match.groups())
    lines = current_log.split('\n')
    if not 0 < start < end < len(lines):
        return 0
    # Match the whole thread id. Each opening, write and exit must be on
    # that thread in this order, with no intervening exit or new stream.
    opened, wrote, done = set(), set(), set()
    for line in lines[start:end]:
        event = re.fullmatch(r'[0-9]{4}-[0-9]{2}-[0-9]{2} [0-9]{2}:[0-9]{2}:[0-9]{2}\.[0-9]{3} '
                             r'T:([1-9][0-9]*) +info <general>: CVideoPlayer::(.+)', line)
        if not event:
            continue
        tid, message = event.groups()
        if message.startswith('OpenVideoStream - '):
            opened.add(tid)
            wrote.discard(tid)
        elif re.fullmatch(r'OpenStream: m_bFullScreenVideo set pre-Configure, viewport [1-9][0-9]*x[1-9][0-9]*',
                          message) and tid in opened:
            wrote.add(tid)
        elif message == 'OnExit()':
            if tid in wrote:
                done.add(tid)
            opened.discard(tid)
            wrote.discard(tid)
    return len(done)


fullscreen_threads = marked_openings()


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
incomplete = []
deaths = []  # (scenario, what)
files = sorted(glob.glob(os.path.join(G, 'tsan', 'race.*')))
for path in files:
    name = os.path.basename(path)
    raw = open(path, 'rb').read()
    data = raw.decode('utf-8', 'replace')
    # cq.py records byte counts. A missing or truncated report file must
    # not turn a race into a passing run.
    if marks and len(raw) < int(marks[-1][1].get(name, 0)):
        incomplete.append(name + ': truncated report file')
    before = len(lines)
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
    if not (len(lines) - before == len(re.findall(r'^WARNING: ThreadSanitizer:', data, re.M)) ==
            len(re.findall(r'^SUMMARY: ThreadSanitizer:', data, re.M))):
        incomplete.append(name + ': incomplete report')
    for m in re.finditer(r'==\d+==ERROR: ThreadSanitizer: ([^\n]*)', data):
        deaths.append((scenario_at(name, m.start()), '%s: %s' % (name, m.group(1)[:120])))
# a Kodi started again (another report file) after one that died without a word of ThreadSanitizer
first = {}
for sname, sizes in marks:
    for f in sizes:
        first.setdefault(f, sname)
if not marks or marks[-1][0] != 'end':
    incomplete.append('missing final mark')
for missing in sorted(set(first) - {os.path.basename(f) for f in files}):
    incomplete.append(missing + ': missing report file')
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
for failure in incomplete:
    print('== Incomplete ThreadSanitizer evidence: ' + failure)
ok = not incomplete
for race, scenario, ran in CHECKS:
    n = sum(k for (s, r), k in table.items() if r == race) if scenario == 'all' else table[(scenario, race)]
    timeouts = logged('timed out waiting for renderer to uninit') if race == 'player-destroy' else 0
    if race == 'renderer-flush':
        timeouts = logged('timed out waiting for renderer to flush')
    died = [w for s, w in deaths if scenario == 'all' or s == scenario]
    if n or timeouts or died:
        verdict = 'FAILED'
    elif incomplete or not ran():
        verdict = 'NOT-RUN'
    else:
        verdict = 'PASSED'
    ok = ok and verdict == 'PASSED'
    detail = '%d report(s)' % n
    if race == 'fullscreen-video':
        detail += ', %d opening thread(s) logged the full-screen write during stops' % fullscreen_threads
    if race == 'renderer-flush':
        detail += ', %d flush timeout(s)' % timeouts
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
