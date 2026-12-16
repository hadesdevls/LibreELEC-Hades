#!/usr/bin/env python3
# Four short WAV songs of one album, tagged (ID3v2.3 chunk and RIFF INFO), for the music library of
# the race checks of tools/regress/conc.   mkmedia.py <output folder>
import math, os, struct, sys

out = sys.argv[1]
os.makedirs(out, exist_ok=True)
RATE, SECONDS = 22050, 20


def id3_frame(fid, text):
    data = b'\x00' + text.encode('latin-1')
    return fid.encode() + struct.pack('>I', len(data)) + b'\x00\x00' + data


def syncsafe(n):
    return bytes([(n >> 21) & 0x7f, (n >> 14) & 0x7f, (n >> 7) & 0x7f, n & 0x7f])


def chunk(cid, data):
    pad = b'\x00' if len(data) % 2 else b''
    return cid + struct.pack('<I', len(data)) + data + pad


for n in range(1, 5):
    title, artist, album = 'Song %d' % n, 'Conc Artist', 'Conc Album'
    frames = (id3_frame('TIT2', title) + id3_frame('TPE1', artist) + id3_frame('TALB', album) +
              id3_frame('TPE2', artist) + id3_frame('TRCK', str(n)) + id3_frame('TYER', '2026'))
    id3 = b'ID3\x03\x00\x00' + syncsafe(len(frames)) + frames
    info = b'INFO' + b''.join(chunk(k, v.encode('latin-1') + b'\x00') for k, v in
                              ((b'INAM', title), (b'IART', artist), (b'IPRD', album), (b'ITRK', str(n))))
    freq = 220.0 * n
    pcm = b''.join(struct.pack('<h', int(6000 * math.sin(2 * math.pi * freq * i / RATE)))
                   for i in range(RATE * SECONDS))
    fmt = struct.pack('<HHIIHH', 1, 1, RATE, RATE * 2, 2, 16)
    body = b'WAVE' + chunk(b'fmt ', fmt) + chunk(b'data', pcm) + chunk(b'LIST', info) + chunk(b'id3 ', id3)
    with open(os.path.join(out, 'song%d.wav' % n), 'wb') as f:
        f.write(b'RIFF' + struct.pack('<I', len(body)) + body)
print('songs', len(os.listdir(out)))
