"""shot.py <ffmpeg> <picture of the screen .ppm> <video of the commentary> <x,y,w,h> [<x,y,size of its squares>]
What a window shows on the screen against the picture of its video that it is, as an FFmpeg of the host decodes it
(BT.601, of the range that it says, scaled by PIL; primaries that are not those of BT.709 are not converted here, and are in
Kodi): how far each of the three colours is, and, for an interlaced one, how much of a comb is left
in it, with that of the picture as it is in the disc to compare."""
import subprocess, sys
import numpy as np
from PIL import Image
ff, shot, video, place = sys.argv[1:5]
x, y, w, h = map(int, place.split(','))
sx, sy, side = map(int, sys.argv[5].split(',')) if len(sys.argv) > 5 else (40, 16, 32)
screen = np.asarray(Image.open(shot).convert('RGB')).astype(np.float32)[y:y + h, x:x + w]
probe = subprocess.run([ff, '-hide_banner', '-i', video], capture_output=True, text=True, stdin=subprocess.DEVNULL).stderr
line = next(l for l in probe.splitlines() if 'Video:' in l)
W, H = next(tuple(int(v) for v in t.split('x')) for t in line.replace(',', ' ').split() if t.count('x') == 1 and t.replace('x', '').isdigit())
interlaced = 'top first' in line or 'bottom first' in line
number = 0
for i in range(16):
    number = number << 1 | int(screen[int((sy + side / 2) * h / H), int((sx + side * (i + .5)) * w / W), 1] > 128)
count = number - (256 if interlaced else 240)
with subprocess.Popen([ff, '-loglevel', 'error', '-i', video, '-frames:v', str(count + 1), '-f', 'rawvideo', '-'],
                      stdout=subprocess.PIPE, stdin=subprocess.DEVNULL) as decoder:
    for _ in range(count + 1):
        raw = decoder.stdout.read(W * H * 3 // 2)
p = np.frombuffer(raw, np.uint8)
Y = p[:W * H].reshape(H, W).astype(np.float32)
U, V = (np.asarray(Image.fromarray(q.reshape(H // 2, W // 2)).resize((W, H), Image.BILINEAR)).astype(np.float32)
        for q in np.split(p[W * H:], 2))
full = 'yuvj' in line
l, u, v = (Y, (U - 128) * 0.878414, (V - 128) * 0.878414) if full else (1.164384 * (Y - 16), U - 128, V - 128)
rgb = np.clip(np.stack([l + 1.596027 * v, l - 0.391762 * u - 0.812968 * v, l + 2.017232 * u], -1), 0, 255)
want = np.asarray(Image.fromarray(np.rint(rgb).astype(np.uint8)).resize((w, h), Image.BOX if w < W else Image.NEAREST)).astype(np.float32)
off = np.abs(screen - want)
print('picture %d of %dx%d%s in %dx%d: mean difference R %.2f G %.2f B %.2f of 255, 99 of 100 within %.0f' % (
    count, W, H, ' interlaced' if interlaced else '', w, h, *off.mean((0, 1)), np.percentile(off, 99)))
if interlaced:
    def comb(a):
        g = a[H // 3:-(H // 3), :, 1]  # inside what moves
        return float(np.abs(g[1:-1] - (g[:-2] + g[2:]) / 2).max(0).mean())
    print('comb: on the screen %.1f, in the disc %.1f' % (comb(screen), comb(rgb)))
