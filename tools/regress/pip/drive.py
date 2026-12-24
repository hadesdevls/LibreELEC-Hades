"""drive.py <pid> <out> <disc> <plan>: drives Kodi by JSON-RPC. The plan is words separated by commas:
 at=S       wait until the film's time is S          sleep=S   wait S seconds
 pause play speed=N seek=S stop                       step=N    N pictures forward in pause
 shot=NAME  the screen of the next picture            mark=NAME threads, memory, time of processor, bytes read
 action=X   an action of Kodi, as a button does       say=NAME  the info labels of the commentary
 subtitle=N the Nth subtitle stream, on, off
 open=DISC  another disc of the bench (or this one), while this one plays"""
import collections, ctypes, json, os, socket, struct, sys, threading, time
pid, out, disc, plan = int(sys.argv[1]), sys.argv[2], sys.argv[3], sys.argv[4]
notes = open(out + '/notes.txt', 'w')
def note(*a):
    print(time.monotonic_ns(), *a, file=notes, flush=True)
def alive():
    try:
        return open(f'/proc/{pid}/stat').read().split(') ')[1][0] != 'Z'
    except OSError:
        return False
s = None
for _ in range(300):
    if not alive():
        print('Kodi ended'); sys.exit(1)
    try:
        s = socket.create_connection(('127.0.0.1', 9090), 1); break
    except OSError:
        time.sleep(0.4)
if not s:
    sys.exit('no JSON-RPC')
s.settimeout(20)
buf = ''; n = 0
dec = json.JSONDecoder()
def call(method, **params):
    global buf, n
    n += 1
    s.sendall(json.dumps({'jsonrpc': '2.0', 'id': n, 'method': method, 'params': params}).encode())
    while True:
        while buf:
            try:
                o, e = dec.raw_decode(buf)
            except ValueError:
                break
            buf = buf[e:].lstrip()
            if o.get('id') == n:
                if 'error' in o:
                    note('error', method, o['error'])
                return o.get('result')
            if 'method' in o:
                note('told', o['method'])
        d = s.recv(65536).decode()
        if not d:
            sys.exit('the connection ended')
        buf += d
def builtin(command):
    """JSON-RPC does not run built-in commands: the event server does"""
    body = b'\1' + command.encode() + b'\0'
    head = b'XBMC\2\0' + (0x0A).to_bytes(2, 'big') + (1).to_bytes(4, 'big') * 2 + len(body).to_bytes(2, 'big')
    with socket.socket(socket.AF_INET, socket.SOCK_DGRAM) as u:
        u.sendto(head + (7).to_bytes(4, 'big') + bytes(10) + body, ('127.0.0.1', 9777))
def player():
    r = call('Player.GetActivePlayers')
    return r[0]['playerid'] if r else None
def seconds():
    p = player()
    if p is None:
        return None
    r = call('Player.GetProperties', playerid=p, properties=['time', 'speed'])
    if not r:
        return None
    t = r['time']
    return t['hours'] * 3600 + t['minutes'] * 60 + t['seconds'] + t['milliseconds'] / 1000
def mark(name):
    task = {}
    for t in os.listdir(f'/proc/{pid}/task'):
        try:
            c = open(f'/proc/{pid}/task/{t}/stat').read()
        except OSError:
            continue
        f = c[c.rindex(')') + 2:].split()
        k = c[c.index('(') + 1:c.rindex(')')]
        v = task.setdefault(k, [0, 0]); v[0] += 1; v[1] += int(f[11]) + int(f[12])
    st = {l.split(':')[0]: l.split(':')[1].strip() for l in open(f'/proc/{pid}/status')}
    io = dict(l.split(': ') for l in open(f'/proc/{pid}/io').read().splitlines())
    note('mark', name, json.dumps({'tasks': task, 'rss': st['VmRSS'], 'threads': int(st['Threads']),
                                   'rchar': int(io['rchar']), 'syscr': int(io['syscr'])}))
# how many times each file of the disc is opened (with the closes, so that two opens are never told as one)
libc = ctypes.CDLL(None)
watch = libc.inotify_init1(0)
folders = {}
for f in ('BDMV', 'BDMV/PLAYLIST', 'BDMV/CLIPINF', 'BDMV/STREAM'):
    folders[libc.inotify_add_watch(watch, (disc + '/' + f).encode(), 0x20 | 0x10)] = f
count = collections.Counter()
def opened():
    while True:
        d = os.read(watch, 1 << 20); at = 0
        while at < len(d):
            w, mask, _, n = struct.unpack_from('iIII', d, at)
            name = d[at + 16:at + 16 + n].rstrip(b'\0').decode()
            if mask & 0x20 and name and not mask & 0x40000000:
                count[folders[w] + '/' + name] += 1
            at += 16 + n
threading.Thread(target=opened, daemon=True).start()
time.sleep(3)
note('open', call('Player.Open', item={'file': disc + '/BDMV/index.bdmv'}))
t0 = time.time()
while seconds() is None and time.time() - t0 < 40:
    time.sleep(0.2)
note('playing', seconds())
for word in plan.split(','):
    k, _, v = word.partition('=')
    if k == 'at':
        t0 = time.time()
        while (x := seconds()) is not None and x < float(v) and time.time() - t0 < 180 and alive():
            time.sleep(0.05)
        note('at', v, x)
    elif k == 'sleep':
        time.sleep(float(v))
    elif k in ('pause', 'play'):
        note(k, seconds(), call('Player.PlayPause', playerid=player(), play=k == 'play'), seconds())
    elif k == 'speed':
        note('speed', v, seconds(), call('Player.SetSpeed', playerid=player(), speed=int(v)))
    elif k == 'seek':
        x = int(float(v) * 1000)
        note('seek', v, seconds())
        call('Player.Seek', playerid=player(), value={'time': {'hours': 0, 'minutes': x // 60000, 'seconds': x // 1000 % 60, 'milliseconds': x % 1000}})
        note('sought', seconds())
    elif k == 'step':
        for _ in range(int(v)):
            builtin('PlayerControl(FrameAdvance(1))'); time.sleep(0.4)
        note('step', v)
    elif k == 'shot':
        with open(out + '/shot.tmp', 'w') as f:
            f.write(v)
        os.rename(out + '/shot.tmp', out + '/shot.want')
        note('shot', v, seconds()); time.sleep(0.4)
    elif k == 'subtitle':
        note('subtitle', v, seconds(), call('Player.SetSubtitle', playerid=player(), subtitle=v if v in ('on', 'off') else int(v)),
             call('Player.GetProperties', playerid=player(), properties=['currentsubtitle', 'subtitleenabled', 'subtitles']))
    elif k == 'open':
        note('open', v, seconds(), call('Player.Open', item={'file': os.path.dirname(disc) + '/' + v + '/BDMV/index.bdmv'}))
        t0 = time.time()
        while ((x := seconds()) is None or x > 5) and time.time() - t0 < 40:
            time.sleep(0.05)
        note('playing', x)
    elif k == 'mark':
        mark(v)
    elif k == 'action':
        note('action', v, seconds(), call('Input.ExecuteAction', action=v))
    elif k == 'say':
        note('say', v, seconds(), json.dumps(call('XBMC.GetInfoLabels', labels=[
            'Player.Process(disccommentary)', 'Player.Process(disccommentarystate)', 'Player.Process(audiodecoder)'])))
    elif k == 'stop':
        call('Player.Stop', playerid=player()); note('stop'); time.sleep(1)
time.sleep(1)
note('opened', json.dumps(dict(sorted(count.items()))))
