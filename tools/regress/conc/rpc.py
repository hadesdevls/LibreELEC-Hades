#!/usr/bin/env python3
# JSON-RPC over Kodi's TCP server on the guest's loopback.
#   rpc.py <method> [params as JSON]
#   rpc.py --toggle <setting id> <times> <ms between>   (a boolean setting, back and forth)
#   rpc.py --seek <seconds> <dir>/<name>.txt   (Player.Seek without a pause on one connection; the counts to that file
#     as it goes, "done" at the end; it ends earlier when <dir>/stop-<name> exists)
import json, os, socket, sys, time


def call(s, method, params):
    # the answer is the object with the id; Kodi also sends its notifications (Player.OnPlay...) on the
    # same connection, before or after it, run together
    s.sendall(json.dumps({"jsonrpc": "2.0", "id": 1, "method": method, "params": params}).encode())
    data, dec = '', json.JSONDecoder()
    while True:
        chunk = s.recv(65536)
        if not chunk:
            raise ConnectionError('closed without an answer')
        data += chunk.decode()
        while data.strip():
            try:
                obj, end = dec.raw_decode(data.lstrip())
            except ValueError:
                break
            data = data.lstrip()[end:]
            if isinstance(obj, dict) and obj.get('id') == 1:
                return obj


s = socket.create_connection(("127.0.0.1", 9090), timeout=20)
if sys.argv[1] == '--toggle':
    sid, times, pause = sys.argv[2], int(sys.argv[3]), int(sys.argv[4]) / 1000.0
    value = call(s, "Settings.GetSettingValue", {"setting": sid})["result"]["value"]
    ok = 0
    for i in range(times):
        value = not value
        r = call(s, "Settings.SetSettingValue", {"setting": sid, "value": value})
        ok += r.get("result") is True
        time.sleep(pause)
    print("toggled", sid, times, "times, accepted", ok, "last", value)
elif sys.argv[1] == '--seek':
    # each seek holds a copy of the player until the player's thread has taken it (see hold.py)
    end, out = time.time() + float(sys.argv[2]), sys.argv[3]
    stop = os.path.join(os.path.dirname(out), 'stop-' + os.path.basename(out)[:-4])
    tries = seeks = 0
    try:
        while time.time() < end and not os.path.exists(stop):
            r = call(s, "Player.Seek", {"playerid": 1, "value": {"percentage": 10 + 30 * (tries % 2)}})
            tries += 1
            if "result" in r:
                seeks += 1
            else:
                time.sleep(0.01)  # (nothing plays)
            if tries % 50 == 0:
                with open(out, 'w') as f:
                    f.write('%d %d\n' % (seeks, tries))
    except (OSError, ConnectionError) as e:
        print("seek loop ended:", e)
    with open(out, 'w') as f:
        f.write('%d %d done\n' % (seeks, tries))
else:
    print(json.dumps(call(s, sys.argv[1], json.loads(sys.argv[2]) if len(sys.argv) > 2 else {})))
