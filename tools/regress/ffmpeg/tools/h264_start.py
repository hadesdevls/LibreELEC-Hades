#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""Exercise FFmpeg's H.264 recovery and the player's actual start decision in MPEG-TS."""
from pathlib import Path
import subprocess
import sys


def ue(value):
    bits = bin(value + 1)[2:]
    return '0' * (len(bits) - 1) + bits


def align(bits):
    return bits + '0' * (-len(bits) % 8)


def pack(bits):
    bits = align(bits)
    return int(bits, 2).to_bytes(len(bits) // 8, 'big')


def nal(header, bits):
    payload = bytearray()
    for byte in pack(bits + '1'):
        if byte <= 3 and payload[-2:] == bytes(2):
            payload.append(3)
        payload.append(byte)
    return bytes([0, 0, 0, 1, header]) + payload


def parameters():
    # Progressive baseline, four 16x16 macroblocks, one reference, frame_num mod 16.
    sps = format(0x42c01e, '024b') + ue(0) * 2 + ue(2) + ue(1) + '0' + ue(1) * 2 + '1100'
    pps = ue(0) * 2 + '00' + ue(0) * 3 + '000' + ue(0) * 3 + '100'
    return nal(0x67, sps) + nal(0x68, pps)


def recovery(count):
    # Recovery point SEI with exact_match_flag set.
    data = pack(ue(count) + '10001')
    return nal(6, format(6, '08b') + format(len(data), '08b') +
               ''.join(format(v, '08b') for v in data))


def picture(index, idr, intra):
    # I_PCM macroblocks let the test check every sample without an encoder.
    bits = ue(0) + ue(2 if intra else 0) + ue(0) + format(index % 16, '04b')
    if idr:
        bits += ue(0)
    if not intra:
        bits += '00'
    bits += ('00' if idr else '0') + ue(0) + ue(1)
    for cell in range(4):
        bits = align(bits + ('' if intra else ue(0)) + ue(25 if intra else 30))
        bits += format(30 + index % 180 + cell * 4, '08b') * 256
        bits += format(92 + cell * 11, '08b') * 64
        bits += format(117 + index % 20, '08b') * 64
    return nal(0x65 if idr else 0x61, bits)


def samples(idr=False, intra=False, point=None, delay=0, count=24):
    for i in range(count):
        refresh = idr and i == 0
        yield nal(9, '000' if refresh or intra else '001')
        if i == 0:
            yield parameters()
        if point is not None and i == delay:
            yield recovery(point)
        yield picture(i, refresh, intra or refresh)


def check(kodi, prefix, out):
    out.mkdir()
    source = kodi / 'xbmc/cores/VideoPlayer/DVDCodecs/Video/DVDVideoCodecFFmpeg.cpp'
    body = source.read_text()
    start = '  if (m_pDecodedFrame->flags & AV_FRAME_FLAG_KEY)'
    stop = '  // push the frame to hw decoder for further processing'
    if body.count(start) != 1 or body.count(stop) != 1:
        raise RuntimeError('Review the player start decision')
    decision = body[body.index(start):body.index(stop)]
    if decision.count('return VC_BUFFER;') != 1:
        raise RuntimeError('Missing the player wait path')
    (out / 'start.inc').write_text(decision)
    begin = '  m_iLastKeyframe++;'
    end = '  m_startedInput = true;'
    if body.count(begin) != 1 or body.count(end) != 1 or body.index(begin) >= body.index(end):
        raise RuntimeError('Review packet history before the start decision')
    (out / 'history.inc').write_text(body[body.index(begin):body.index(end)])
    player = out / 'player'
    subprocess.run(['g++', '-std=c++20', '-O1', '-Wall', '-Wextra', '-UNDEBUG',
                    '-fsanitize=address,undefined', '-fno-sanitize-recover=undefined',
                    '-I', out, '-I', prefix / 'include', '-o', player,
                    Path(__file__).with_name('h264_start.cpp'), '-L', prefix / 'lib',
                    '-lavformat', '-lavcodec', '-lavutil', '-lm', '-latomic', '-pthread'], check=True)
    subprocess.run([player], check=True, timeout=30)
    cases = [('idr', dict(idr=True), 0, 1), ('no-recovery', {}, 24, 0),
             ('two', dict(point=2), 2, 0), ('four', dict(point=4), 4, 0),
             ('later', dict(point=2, delay=8), 10, 0), ('unmarked', dict(intra=True), 1, 0),
             ('immediate', dict(intra=True, point=0), 0, 1),
             ('fast-intra', dict(intra=True, count=420), 1, 0),
             ('fast-refresh', dict(point=2, delay=8, count=420), 10, 0),
             ('fast-no-recovery', dict(count=420), 420, 0)]
    for name, options, first, keys in cases:
        count = options.get('count', 24)
        rate = '60000/1001' if count == 420 else '25'
        annex = out / (name + '.264')
        ts = out / (name + '.ts')
        annex.write_bytes(b''.join(samples(**options)))
        # Keep the pictures before recovery, as when tuning in to a channel.
        subprocess.run([prefix / 'bin/ffmpeg', '-nostdin', '-n', '-v', 'error', '-r', rate,
                        '-f', 'h264', '-i', annex, '-map', '0:v', '-c', 'copy', '-copyinkf',
                        '-muxdelay', '0', '-f', 'mpegts', ts], check=True, timeout=30)
        for threads in (1, 4):
            subprocess.run([player, ts, str(threads), str(first), str(keys), str(count)],
                           check=True, timeout=30)
            print('ok:', name, threads, 'threads,', count - first, 'pictures')
    print('H264 START PASSED')


if __name__ == '__main__':
    check(*(Path(p).absolute() for p in sys.argv[1:]))
