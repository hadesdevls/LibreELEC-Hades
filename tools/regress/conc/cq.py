#!/usr/bin/env python3
# Drives the guest of cq.sh through the root shell on its second serial port:
# the scenarios of the race checks of tools/regress/conc, each between two MARK lines (the sizes of the reports of
# ThreadSanitizer then, which tsan-sort.py uses to give each report its scenario).
#   cq.py <run dir> <sha256 of the kodi.bin bound over the image's>
import json, os, re, socket, sys, time, uuid

R, WANT = sys.argv[1], sys.argv[2]
ANSI = re.compile(r'\x1b\[[0-9;]*[A-Za-z]')
S = None


def say(*a):
    print(*a, flush=True)


def run(cmd, timeout=60):
    global S
    if S is None:
        S = socket.socket(socket.AF_UNIX)
        S.connect(os.path.join(R, 'sh.sock'))
        S.settimeout(2)
        time.sleep(0.5)
    hx = uuid.uuid4().hex[:8]
    tag, begin = 'DONE' + hx, 'BEGIN' + hx + '\n'
    # (the guest's shell echoes what it reads, prompt and all: the output is what comes between the two marks, which
    # the echoed command only has with quotes in them)
    S.sendall(('\necho BE""GIN%s; %s%s; echo DO""NE%s\n' % (hx, cmd, ' :' if cmd.rstrip().endswith('&') else '', hx)).encode())
    buf = b''
    t0 = time.time()
    while time.time() - t0 < timeout:
        try:
            d = S.recv(65536)
        except socket.timeout:
            continue
        if not d:
            break
        buf += d
        if tag.encode() in buf:
            break
    out = ANSI.sub('', buf.decode('utf-8', 'replace').replace('\r', ''))
    if tag not in out:
        return out + '\n[TIMEOUT]'
    out = out.split(tag)[0]
    return out.split(begin, 1)[1] if begin in out else out


def rpc(method, params=None, timeout=90):
    p = json.dumps(params or {})
    out = run("python3 /storage/pay/rpc.py %s '%s'" % (method, p), timeout)
    for line in reversed(out.strip().split('\n')):
        line = line.strip()
        if line.startswith('{'):
            try:
                return json.loads(line)
            except ValueError:
                break
    return {'raw': out.strip()[-300:]}


def labels(*names):
    r = rpc('XBMC.GetInfoLabels', {'labels': list(names)})
    return r.get('result', {})


def k(action, wait=1.0):
    run('kodi-send --action="%s" > /dev/null' % action)
    time.sleep(wait)


def mark(name):
    sizes = run('for f in /storage/tsan/race.*; do [ -f "$f" ] && echo "$f $(wc -c < "$f")"; done', 30)
    items = [l.split() for l in sizes.split('\n') if l.startswith('/storage/tsan/race.')]
    say('MARK %s %s' % (name, ' '.join('%s=%s' % (os.path.basename(x[0]), x[1]) for x in items if len(x) == 2)))


def wait_file(path, limit):
    t0 = time.time()
    while time.time() - t0 < limit:
        if 'YES' in run('[ -f %s ] && echo Y""ES' % path, 15):
            return True
        time.sleep(5)
    return False


def window():
    return labels('System.CurrentWindow', 'System.CurrentControl', 'Window.Property(xmlfile)')


def focused():
    return labels('System.CurrentControl').get('System.CurrentControl', '')


def wait_window(name, limit):
    t0 = time.time()
    while time.time() - t0 < limit:
        w = labels('System.CurrentWindow').get('System.CurrentWindow', '')
        if w == name:
            return w
        time.sleep(2)
    return 'NOT ' + name + ' but ' + w


def pick(wanted, limit=12):
    # the focused item of the dialog moved on until it is the one wanted, then selected (down in a list; right in a
    # panel of thumbnails, where down does not move)
    move = 'Down'
    for i in range(limit):
        now = focused()
        if now == wanted:
            k('Action(Select)', 3)
            return True
        k('Action(%s)' % move, 1.5)
        if focused() == now:
            move = 'Right' if move == 'Down' else 'Down'
    return False


def back_to(name, limit=6):
    # Back until the window is that one (the art type dialog opens again after a choice)
    for i in range(limit):
        if labels('System.CurrentWindow').get('System.CurrentWindow', '') == name:
            return True
        k('Action(Back)', 3)
    return False


def wait_done(name, limit):
    # an add-on's loop (loop.py, sub.py, hold.py: <name> is loop-m and the like) told to stop, and waited for until it
    # wrote its last count
    run('touch /storage/sv/stop-%s' % name)
    t0 = time.time()
    while time.time() - t0 < limit:
        if 'YES' in run('grep -q done /storage/sv/%s.txt 2> /dev/null && echo Y""ES' % name, 15):
            return True
        time.sleep(5)
    return False


def count(pattern):
    out = run("grep -a -c -E '%s' /storage/.kodi/temp/kodi.log" % pattern, 30).strip().split('\n')
    try:
        return int(out[-1].strip())
    except ValueError:
        return -1


# ---------------------------------------------------------------------------------------------- start
say('waiting for Kodi')
for i in range(240):
    time.sleep(5)
    try:
        if run('grep -a -c "load skin from" /storage/.kodi/temp/kodi.log', 10).strip().endswith('1'):
            break
    except OSError:
        pass
time.sleep(30)
got = run('sha256sum /usr/lib/kodi/kodi.bin', 120)
say('CHECK kodi.bin in the guest', 'WANTED' if WANT in got else 'NOT THE ONE WANTED: ' + got.strip()[-80:])
say('CHECK tsan', run('ls /storage/tsan/; grep -a -c ThreadSanitizer /storage/tsan/race.* 2> /dev/null').strip()[-200:])
k('Dialog.Close(all,true)', 3)
mark('startup')

# ------------------------------------------------------------------- music: the art of an album (CSetArtJob)
def scenario_musicart():
    say('STEP scan', rpc('AudioLibrary.Scan', {'directory': '/storage/pay/music/', 'showdialogs': False}))
    albums = {}
    for i in range(60):
        time.sleep(5)
        albums = rpc('AudioLibrary.GetAlbums', {'properties': ['title', 'thumbnail']})
        if albums.get('result', {}).get('albums'):
            break
    alist = albums.get('result', {}).get('albums') or []
    say('STEP albums', alist)
    if alist:
        aid = alist[0]['albumid']
        say('STEP playlist', rpc('Playlist.Clear', {'playlistid': 0}),
            rpc('Playlist.Add', {'playlistid': 0, 'item': {'albumid': aid}}))
        say('STEP play', rpc('Player.Open', {'item': {'playlistid': 0, 'position': 0}, 'options': {'repeat': 'all'}}))
        time.sleep(8)
        k('RunScript(/storage/pay/loop.py,600,m)', 3)
        # (the interface is driven by its keys and the labels it shows; a step that did not open what it should is tried
        # again, a round that still fails is left, and the rounds go on until two art changes or eight rounds)
        chosen = 0
        for round_ in range(8):
            if chosen >= 2:
                break
            choice = ('No art', 'Local art')[chosen % 2]
            say('STEP window', rpc('GUI.ActivateWindow', {'window': 'music', 'parameters': ['musicdb://albums/']}))
            time.sleep(6)
            for attempt in range(3):
                k('Action(Info)', 3)
                got = wait_window('Music info', 20)
                if got == 'Music info':
                    break
                say('STEP focus', focused())
                k('Action(Right)', 2)
            say('STEP info', got)
            if got != 'Music info':
                say('STEP back', back_to('Music'))
                continue
            time.sleep(3)
            for attempt in range(3):
                k('SetFocus(10)', 2)
                k('Action(Select)', 3)
                got = wait_window('Select dialog', 15)
                if got == 'Select dialog':
                    break
                say('STEP focus', focused())
            say('STEP arttype', got)
            if got != 'Select dialog':
                say('STEP back', back_to('Music'))
                continue
            say('STEP thumbnail', pick('Thumbnail'))
            say('STEP browser', wait_window('File browser', 30))
            if pick(choice):
                say('STEP chose', choice)
                chosen += 1
            else:
                say('STEP no item', choice)
            time.sleep(8)
            say('STEP back', back_to('Music'))
        say('STEP loop-m ended', wait_done('loop-m', 60))
        say('COUNT loop-m', run('cat /storage/sv/loop-m.txt').strip()[-20:])
        say('STEP stop', rpc('Player.Stop', {'playerid': 0}))
        time.sleep(4)

# ------------------------------------------------- video: a playlist shown, listed and read by other threads
def scenario_videoplaylist():
    rpc('Playlist.Clear', {'playlistid': 1})
    for i in range(1, 5):
        rpc('Playlist.Add', {'playlistid': 1, 'item': {'file': '/storage/v/c%d.mkv' % i}})
    say('STEP vplay', rpc('Player.Open', {'item': {'playlistid': 1, 'position': 0}, 'options': {'repeat': 'all'}}))
    time.sleep(6)
    say('STEP vwindow', rpc('GUI.ActivateWindow', {'window': 'videoplaylist'}))
    time.sleep(5)
    k('RunScript(/storage/pay/loop.py,300,v)', 3)
    for i in range(12):
        rpc('Player.GoTo', {'playerid': 1, 'to': 'next'})
        if i % 3 == 0:
            rpc('Playlist.Add', {'playlistid': 1, 'item': {'file': '/storage/v/c5.mkv'}})
        elif i % 3 == 1:
            rpc('Playlist.Remove', {'playlistid': 1, 'position': 4})
        say('STEP round', i)
        time.sleep(3)
        # what the playlist window shows after the change, against the playlist (the window lists it again on each
        # change: on the main thread since the change of the playlists)
        shown = rpc('XBMC.GetInfoLabels', {'labels': ['Playlist.Length(video)', 'Container.NumItems']}).get('result', {})
        active = rpc('XBMC.GetInfoBooleans', {'booleans': ['Window.IsActive(videoplaylist)']}).get('result', {})
        say('WINDOW %d length=%s shown=%s active=%s' % (i, shown.get('Playlist.Length(video)', '?') or '?',
                                                       shown.get('Container.NumItems', '?') or '?',
                                                       active.get('Window.IsActive(videoplaylist)', '?')))
    say('STEP loop-v ended', wait_done('loop-v', 60))
    say('COUNT loop-v', run('cat /storage/sv/loop-v.txt').strip()[-20:])

# ------------------------- the player's item: another file asked for while it plays, the subtitles toggled
def scenario_mitem():
    # (an add-on's thread shows and hides them without a pause: each change reads the item; each Player.Open while a
    # file plays has the player's thread give the item another file)
    k('RunScript(/storage/pay/sub.py,300,m)', 3)
    for i in range(30):
        say('STEP open', i, str(rpc('Player.Open', {'item': {'file': '/storage/v/c%d.mkv' % (i % 4 + 1)}}))[:80])
        time.sleep(2)
    say('STEP sub-m ended', wait_done('sub-m', 60))
    say('COUNT sub-m', run('cat /storage/sv/sub-m.txt').strip()[-20:])

# ------------------------------------- a stop while other threads hold the player (seeks of an add-on and JSON-RPC)
# (the stop goes by kodi-send, so that the JSON-RPC thread keeps seeking through it)
def scenario_stop():
    before = {p: count(p) for p in ('timed out waiting for renderer to uninit', 'another thread still holds the player',
                                    'let go of by the other thread: destroyed')}
    k('RunScript(/storage/pay/hold.py,600,h)', 2)
    run('python3 /storage/pay/rpc.py --seek 600 /storage/sv/seek-rpc.txt > /dev/null 2>&1 &', 10)
    stop_start = count('^')
    for i in range(48):
        rpc('Player.Open', {'item': {'file': '/storage/v/c%d.mkv' % (i % 4 + 1)}})
        time.sleep(2.5)
        k('PlayerControl(Stop)', 1.5)
    say('STEP hold-h ended', wait_done('hold-h', 60), wait_done('seek-rpc', 60))
    time.sleep(10)
    say('COUNT hold-h', run('cat /storage/sv/hold-h.txt').strip()[-20:])
    say('COUNT seek-rpc', run('cat /storage/sv/seek-rpc.txt').strip()[-20:])
    say('COUNT stop-log-lines', stop_start, count('^'))
    for p, n0 in before.items():
        say('COUNT log "%s" %d' % (p, count(p) - n0))

# ------------------------------------------------------------------------------- the scenarios, in order
# (CQ_SCENARIOS: a comma list of those to run; the others are left out, their checks NOT-RUN)
WANTED = os.environ.get('CQ_SCENARIOS', 'musicart,videoplaylist,mitem,stop').split(',')
for name, scenario in (('musicart', scenario_musicart), ('videoplaylist', scenario_videoplaylist),
                       ('mitem', scenario_mitem), ('stop', scenario_stop)):
    if name in WANTED:
        scenario()
    else:
        say('SKIP', name)
    mark(name)

say('CHECK crashes', run('ls /storage/.kodi/temp/ | grep -c -i crash').strip()[-10:])
say('CHECK kodi.bin at the end', 'WANTED' if WANT in run('sha256sum /usr/lib/kodi/kodi.bin', 120) else 'NOT THE ONE WANTED')
say('CHECK pid', run('pidof kodi.bin').strip()[-20:])
run('sync', 60)
mark('end')
