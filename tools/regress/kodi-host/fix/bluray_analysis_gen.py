#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# bluray_analysis_gen.py <folder>: the clips of bluray_analysis_test.cpp, made from nothing but numbers. Each is a
# BDAV MPEG-2 transport stream as a Blu-ray clip is (.m2ts: packets of 192 bytes, PAT and PMT with the HDMV
# registration, the PIDs of a disc):
#   h264-<rate>    H.264 (an IDR picture of I_PCM macroblocks, P pictures that skip every macroblock, NAL filler to
#                  about 3.2 MB/s), its VUI declaring the rate in the form of the discs (num_units_in_tick, twice the
#                  rate as time_scale); Blu-ray LPCM; a PG stream whose first display set comes at 4 s, after the
#                  10 MB that Kodi lets FFmpeg's analysis read of a disc. 1080p at 23.976, 24 and 25, 720p at 50
#                  and 59.94
#   h264-novui     no timing in the VUI
#   h264-double    720p at 59.94 whose pictures are shown doubled and tripled (picture timing SEI, pic_struct 7
#                  and 8: film carried at 59.94)
#   h264-picframe  a picture timing SEI on every picture, pic_struct 0 (a frame)
#   h264-topbottom a picture timing SEI on every picture, pic_struct 3 (a frame shown top field first)
#   h264-field     1080i at 29.97 coded as fields, each field a PES packet of its own as on a disc
#   hevc-<name>    HEVC parameter sets and slice headers, at 2160p: 23976 and 50 (VUI timing 1001/24000, 1/50),
#                  novui, double (pic_struct 7 and 8), field (pic_struct 1 and 2) and picframe (pic_struct 0).
#                  Their slice data is not coded video: libavcodec's parser reads the parameter sets and the slice
#                  header and nothing after, and FFmpeg's analysis takes their rates from their timestamps.

import os
import struct
import sys

PID_PMT = 0x100
PID_PCR = 0x1001
PID_VIDEO = 0x1011
PID_AUDIO = 0x1100
PID_PG = 0x1200


class BitWriter:
    def __init__(self):
        self.out = bytearray()
        self.acc = 0
        self.n = 0

    def u(self, nbits, value):
        for i in range(nbits - 1, -1, -1):
            self.acc = (self.acc << 1) | ((value >> i) & 1)
            self.n += 1
            if self.n == 8:
                self.out.append(self.acc)
                self.acc = 0
                self.n = 0

    def ue(self, value):
        v = value + 1
        length = v.bit_length()
        self.u(length - 1, 0)
        self.u(length, v)

    def se(self, value):
        self.ue(2 * value - 1 if value > 0 else -2 * value)

    def align_zero(self):
        while self.n:
            self.u(1, 0)

    def trailing(self):
        self.u(1, 1)
        self.align_zero()

    def raw(self, data):
        assert self.n == 0
        self.out += data

    def bytes(self):
        assert self.n == 0
        return bytes(self.out)


def u8(v):
    return struct.pack('>B', v)


def u16(v):
    return struct.pack('>H', v)


def u32(v):
    return struct.pack('>I', v)


def crc32_mpeg(data):
    crc = 0xFFFFFFFF
    for b in data:
        crc ^= b << 24
        for _ in range(8):
            crc = ((crc << 1) ^ 0x04C11DB7) & 0xFFFFFFFF if crc & 0x80000000 else (crc << 1) & 0xFFFFFFFF
    return crc


def escaped(header, rbsp):
    """a NAL unit with its start code: the header bytes, then the RBSP with emulation prevention"""
    out = bytearray(b'\x00\x00\x00\x01' + header)
    zeros = 0
    for b in rbsp:
        if zeros >= 2 and b <= 3:
            out.append(3)
            zeros = 0
        out.append(b)
        zeros = zeros + 1 if b == 0 else 0
    return bytes(out)

# ------------------------------------------------------------------------------------------------ H.264


def h264_nal(ref_idc, kind, rbsp):
    return escaped(bytes([(ref_idc << 5) | kind]), rbsp)


def h264_sps(width, height, num, den, timing=True, pic_struct=False, fields=False):
    mbw = (width + 15) // 16
    mbh = (height + 15) // 16
    if fields:
        mbh = (mbh + 1) // 2 * 2
    w = BitWriter()
    w.u(8, 100)            # High
    w.u(8, 0)
    w.u(8, 41)
    w.ue(0)                # sps id
    w.ue(1)                # 4:2:0
    w.ue(0)
    w.ue(0)
    w.u(1, 0)
    w.u(1, 0)              # no scaling matrix
    w.ue(0)                # log2_max_frame_num_minus4
    w.ue(2)                # pic_order_cnt_type 2
    w.ue(1)                # max_num_ref_frames
    w.u(1, 0)
    w.ue(mbw - 1)
    w.ue((mbh // 2 if fields else mbh) - 1)   # in map units: pairs of macroblock rows for fields
    w.u(1, 0 if fields else 1)                # frame_mbs_only
    if fields:
        w.u(1, 0)          # mb_adaptive_frame_field
    w.u(1, 1)
    crop = mbh * 16 - height
    if crop:
        w.u(1, 1)
        w.ue(0)
        w.ue(0)
        w.ue(0)
        w.ue(crop // (4 if fields else 2))
    else:
        w.u(1, 0)
    w.u(1, 1)              # vui
    w.u(1, 1)              # aspect ratio 1:1
    w.u(8, 1)
    w.u(1, 0)
    w.u(1, 1)              # video signal type
    w.u(3, 5)
    w.u(1, 0)
    w.u(1, 1)
    w.u(8, 1)
    w.u(8, 1)
    w.u(8, 1)
    w.u(1, 0)
    w.u(1, 1 if timing else 0)
    if timing:
        w.u(32, den)       # num_units_in_tick
        w.u(32, 2 * num)   # time_scale
        w.u(1, 1)          # fixed_frame_rate
    w.u(1, 0)              # nal_hrd
    w.u(1, 0)              # vcl_hrd
    w.u(1, 1 if pic_struct else 0)
    w.u(1, 0)              # bitstream_restriction
    w.trailing()
    return h264_nal(3, 7, w.bytes())


def h264_pps():
    w = BitWriter()
    w.ue(0)
    w.ue(0)
    w.u(1, 0)              # CAVLC
    w.u(1, 0)
    w.ue(0)
    w.ue(0)
    w.ue(0)
    w.u(1, 0)
    w.u(2, 0)
    w.se(0)
    w.se(0)
    w.se(0)
    w.u(1, 1)
    w.u(1, 0)
    w.u(1, 0)
    w.trailing()
    return h264_nal(3, 8, w.bytes())


def h264_aud(primary):
    w = BitWriter()
    w.u(3, primary)
    w.trailing()
    return h264_nal(0, 9, w.bytes())


# NumClockTS of each pic_struct (H.264 Table D-1)
H264_CLOCKS = {0: 1, 1: 1, 2: 1, 3: 2, 4: 2, 5: 3, 6: 3, 7: 2, 8: 3}


def h264_pic_timing(pic_struct):
    """a picture timing SEI without HRD: pic_struct and a clock_timestamp_flag of 0 for each clock"""
    w = BitWriter()
    w.u(4, pic_struct)
    w.u(H264_CLOCKS[pic_struct], 0)
    w.u(1, 1)              # bit_equal_to_one
    w.align_zero()
    payload = w.bytes()
    return h264_nal(0, 6, bytes([1, len(payload)]) + payload + b'\x80')


def ycbcr(r, g, b):
    y = 16 + (65.738 * r + 129.057 * g + 25.064 * b) / 256
    cb = 128 + (-37.945 * r - 74.494 * g + 112.439 * b) / 256
    cr = 128 + (112.439 * r - 94.154 * g - 18.285 * b) / 256
    return tuple(max(16, min(235, int(round(v)))) for v in (y, cb, cr))


def h264_idr(width, height, idr_id):
    mbs = ((width + 15) // 16) * ((height + 15) // 16)
    y, cb, cr = ycbcr(40, 60, 200)
    pcm = bytes([y]) * 256 + bytes([cb]) * 64 + bytes([cr]) * 64
    w = BitWriter()
    w.ue(0)
    w.ue(7)                # I, all slices
    w.ue(0)
    w.u(4, 0)
    w.ue(idr_id & 0xFFFF)
    w.u(1, 0)
    w.u(1, 0)
    w.se(0)
    w.ue(1)                # no deblocking
    for _ in range(mbs):
        w.ue(25)           # I_PCM
        w.align_zero()
        w.raw(pcm)
    w.trailing()
    return h264_nal(3, 5, w.bytes())


def h264_p(width, height, frame_num):
    mbs = ((width + 15) // 16) * ((height + 15) // 16)
    w = BitWriter()
    w.ue(0)
    w.ue(5)                # P, all slices
    w.ue(0)
    w.u(4, frame_num & 0xF)
    w.u(1, 0)
    w.u(1, 0)
    w.u(1, 0)
    w.se(0)
    w.ue(1)
    w.ue(mbs)              # every macroblock skipped
    w.trailing()
    return h264_nal(2, 1, w.bytes())


def h264_field(idr, bottom):
    """the header of an I slice of one field (frame_num 0, both fields reference pictures), then bytes that are not
    coded video"""
    w = BitWriter()
    w.ue(0)
    w.ue(7)
    w.ue(0)
    w.u(4, 0)
    w.u(1, 1)              # field_pic_flag
    w.u(1, 1 if bottom else 0)
    if idr:
        w.ue(0)            # idr_pic_id
        w.u(1, 0)
        w.u(1, 0)
    else:
        w.u(1, 0)          # adaptive_ref_pic_marking_mode
    w.se(0)
    w.ue(1)
    w.u(1, 1)
    w.align_zero()
    w.raw(bytes([0xA5, 0x5A]) * 256)
    return h264_nal(3, 5 if idr else 1, w.bytes())


def field_clip():
    """1080i at 29.97: each frame two fields, each field a PES packet of its own"""
    mux = Muxer([(PID_VIDEO, 0x1B)])
    sps = h264_sps(1920, 1080, 30000, 1001, fields=True) + h264_pps()
    start = 90000 * 10
    for f in range(4):
        pts = start + f * 3003
        mux.pat_pmt()
        mux.pcr(pts - 45000)
        mux.pes_packets(PID_VIDEO, pes(0xE0, h264_aud(0) + (sps if f == 0 else b'') + h264_field(f == 0, False), pts,
                                       bounded=False))
        mux.pes_packets(PID_VIDEO, pes(0xE0, h264_aud(0) + h264_field(False, True), pts + 1501, bounded=False))
    return mux.finish()


def h264_filler(size):
    if size <= 6:
        return b''
    return b'\x00\x00\x00\x01\x0c' + b'\xff' * (size - 6) + b'\x80'

# ------------------------------------------------------------------------------------------------ HEVC


def hevc_nal(kind, rbsp):
    return escaped(bytes([kind << 1, 1]), rbsp)


def hevc_ptl(w, level):
    w.u(2, 0)              # profile space
    w.u(1, 0)              # tier
    w.u(5, 1)              # Main
    w.u(32, 0x60000000)    # compatible with Main and Main 10
    w.u(1, 1)              # progressive source
    w.u(1, 0)
    w.u(1, 0)
    w.u(1, 1)              # frame only
    w.u(32, 0)             # 43 reserved bits and general_inbld_flag
    w.u(12, 0)
    w.u(8, level)


def hevc_vps():
    w = BitWriter()
    w.u(4, 0)
    w.u(1, 1)
    w.u(1, 1)
    w.u(6, 0)              # max layers - 1
    w.u(3, 0)              # max sub layers - 1
    w.u(1, 1)
    w.u(16, 0xFFFF)
    hevc_ptl(w, 153)
    w.u(1, 1)              # sub layer ordering info present
    w.ue(0)
    w.ue(0)
    w.ue(0)
    w.u(6, 0)              # max layer id
    w.ue(0)                # layer sets - 1
    w.u(1, 0)              # no timing in the VPS
    w.u(1, 0)
    w.trailing()
    return hevc_nal(32, w.bytes())


def hevc_sps(width, height, num, den, timing=True, field_info=False):
    w = BitWriter()
    w.u(4, 0)
    w.u(3, 0)
    w.u(1, 1)
    hevc_ptl(w, 153)
    w.ue(0)                # sps id
    w.ue(1)                # 4:2:0
    w.ue(width)
    w.ue(height)
    w.u(1, 0)              # no conformance window
    w.ue(0)
    w.ue(0)
    w.ue(4)                # log2_max_pic_order_cnt_lsb_minus4
    w.u(1, 1)
    w.ue(0)
    w.ue(0)
    w.ue(0)
    w.ue(0)                # min coding block 8
    w.ue(3)                # coding tree block 64
    w.ue(0)                # min transform block 4
    w.ue(3)                # max transform block 32
    w.ue(0)
    w.ue(0)
    w.u(1, 0)              # scaling lists
    w.u(1, 0)              # AMP
    w.u(1, 0)              # SAO
    w.u(1, 0)              # PCM
    w.ue(0)                # short term reference picture sets
    w.u(1, 0)
    w.u(1, 0)
    w.u(1, 0)
    w.u(1, 1)              # VUI
    w.u(1, 0)              # aspect ratio
    w.u(1, 0)              # overscan
    w.u(1, 0)              # video signal type
    w.u(1, 0)              # chroma location
    w.u(1, 0)              # neutral chroma
    w.u(1, 0)              # field_seq_flag
    w.u(1, 1 if field_info else 0)
    w.u(1, 0)              # default display window
    w.u(1, 1 if timing else 0)
    if timing:
        w.u(32, den)       # vui_num_units_in_tick
        w.u(32, num)       # vui_time_scale
        w.u(1, 0)
        w.u(1, 0)          # no HRD
    w.u(1, 0)              # bitstream restriction
    w.u(1, 0)              # no extension
    w.trailing()
    return hevc_nal(33, w.bytes())


def hevc_pps():
    w = BitWriter()
    w.ue(0)
    w.ue(0)
    w.u(1, 0)
    w.u(1, 0)
    w.u(3, 0)
    w.u(1, 0)
    w.u(1, 0)
    w.ue(0)
    w.ue(0)
    w.se(0)
    w.u(1, 0)
    w.u(1, 0)
    w.u(1, 0)
    w.se(0)
    w.se(0)
    w.u(1, 0)
    w.u(1, 0)
    w.u(1, 0)
    w.u(1, 0)
    w.u(1, 0)              # tiles
    w.u(1, 0)              # entropy coding sync
    w.u(1, 0)              # loop filter across slices
    w.u(1, 0)              # deblocking control
    w.u(1, 0)
    w.u(1, 0)
    w.ue(0)
    w.u(1, 0)
    w.u(1, 0)
    w.trailing()
    return hevc_nal(34, w.bytes())


def hevc_pic_timing(pic_struct):
    """a prefix SEI with a picture timing message: pic_struct, source_scan_type 1 (progressive), duplicate_flag 0"""
    w = BitWriter()
    w.u(4, pic_struct)
    w.u(2, 1)
    w.u(1, 0)
    w.u(1, 1)              # payload_bit_equal_to_one
    payload = w.bytes()
    return hevc_nal(39, bytes([1, len(payload)]) + payload + b'\x80')


def hevc_idr():
    """an IDR_W_RADL slice: its header, then bytes that are not coded video"""
    w = BitWriter()
    w.u(1, 1)              # first slice segment of the picture
    w.u(1, 0)
    w.ue(0)                # pps id
    w.ue(2)                # I
    w.se(0)                # slice_qp_delta
    w.u(1, 1)              # byte_alignment()
    w.align_zero()
    w.raw(bytes([0xA5, 0x5A]) * 512)
    return hevc_nal(19, w.bytes())

# ------------------------------------------------------------------------------------------------ PG


def segment(kind, payload):
    return u8(kind) + u16(len(payload)) + payload


def pg_display_set(number, on, width, height):
    pcs = u16(width) + u16(height) + u8(1 << 4) + u16(number) + u8((2 if on else 0) << 6) + u8(0) + u8(0)
    pcs += u8(1) + u16(1) + u8(0) + u8(0) + u16(100) + u16(300) if on else u8(0)
    segs = [segment(0x16, pcs), segment(0x17, u8(1) + u8(0) + u16(100) + u16(300) + u16(64) + u16(16))]
    if on:
        segs.append(segment(0x14, u8(0) + u8(0) + bytes([1, 200, 128, 128, 255])))
        rle = (b'\x00' + bytes([0xC0, 64, 1]) + b'\x00\x00') * 16   # a run of 64 of colour 1, end of line
        data = u16(64) + u16(16) + rle
        segs.append(segment(0x15, u16(1) + u8(0) + u8(0xC0) + struct.pack('>I', len(data))[1:] + data))
    segs.append(segment(0x80, b''))
    return segs

# ------------------------------------------------------------------------------------------------ the stream


def pts_bytes(prefix, ts):
    return bytes([(prefix << 4) | (((ts >> 30) & 7) << 1) | 1, (ts >> 22) & 0xFF, (((ts >> 15) & 0x7F) << 1) | 1,
                  (ts >> 7) & 0xFF, ((ts & 0x7F) << 1) | 1])


def pes(stream_id, payload, pts, dts=None, bounded=True):
    if dts is not None and dts != pts:
        hdr = bytes([0x80, 0xC0, 10]) + pts_bytes(3, pts) + pts_bytes(1, dts)
    else:
        hdr = bytes([0x80, 0x80, 5]) + pts_bytes(2, pts)
    length = len(hdr) + len(payload)
    if not bounded or length > 0xFFFF:
        length = 0
    return b'\x00\x00\x01' + bytes([stream_id]) + u16(length) + hdr + payload


class Muxer:
    def __init__(self, streams):
        self.streams = streams
        self.packets = []
        self.cc = {}
        self.ats = 0

    def ts(self, pid, payload, pusi, af=None):
        cc = self.cc.get(pid, 0)
        if payload:
            self.cc[pid] = (cc + 1) & 0xF
        head = bytes([0x47, (0x40 if pusi else 0) | (pid >> 8), pid & 0xFF])
        if af is None and len(payload) == 184:
            pkt = head + bytes([0x10 | cc]) + payload
        else:
            af_len = 183 - len(payload)
            if af_len == 0:
                field = b'\x00'
            else:
                body = af if af else b'\x00'
                field = bytes([af_len]) + body + b'\xff' * (af_len - len(body))
            pkt = head + bytes([(0x30 if payload else 0x20) | cc]) + field + payload
        assert len(pkt) == 188
        self.packets.append(u32(self.ats & 0x3FFFFFFF) + pkt)
        self.ats += 1000

    def section(self, pid, table):
        data = b'\x00' + table + u32(crc32_mpeg(table))
        self.ts(pid, data + b'\xff' * (184 - len(data)), True)

    def pat_pmt(self):
        self.section(0, bytes([0x00]) + u16(0xB000 | 13) + u16(1) + bytes([0xC1, 0, 0]) + u16(1) + u16(0xE000 | PID_PMT))
        es = b''.join(u8(st) + u16(0xE000 | pid) + u16(0xF000) for pid, st in self.streams)
        info = b'\x05\x04HDMV'
        body = u16(1) + bytes([0xC1, 0, 0]) + u16(0xE000 | PID_PCR) + u16(0xF000 | len(info)) + info + es
        self.section(PID_PMT, bytes([0x02]) + u16(0xB000 | (len(body) + 4)) + body)

    def pcr(self, pcr90):
        base = pcr90 & ((1 << 33) - 1)
        af = bytes([0x10, (base >> 25) & 0xFF, (base >> 17) & 0xFF, (base >> 9) & 0xFF, (base >> 1) & 0xFF,
                    ((base & 1) << 7) | 0x7E, 0])
        self.ts(PID_PCR, b'', False, af=af)

    def pes_packets(self, pid, data):
        first = True
        while data:
            self.ts(pid, data[:184], first)
            data = data[184:]
            first = False

    def finish(self):
        null = b'\x47\x1f\xff\x10' + b'\xff' * 184
        while len(self.packets) % 32:
            self.packets.append(u32(self.ats & 0x3FFFFFFF) + null)
            self.ats += 1000
        return b''.join(self.packets)


def clip(codec, seconds, fps, size, byte_rate=0, audio=False, pg_at=None, timing=True, pic_structs=None):
    """pic_structs: the pic_struct of each picture in turn, in a picture timing SEI; None: no SEI"""
    num, den = fps
    width, height = size
    frames = int(round(seconds * num / den))
    tick = 90000 * den / num
    gop = max(1, int(round(num / den)))
    start = 90000 * 10
    streams = [(PID_VIDEO, 0x1B if codec == 'h264' else 0x24)]
    if audio:
        streams.append((PID_AUDIO, 0x80))
    if pg_at is not None:
        streams.append((PID_PG, 0x90))
    mux = Muxer(streams)
    frame_bytes = int(round(byte_rate * den / num)) if byte_rate else 0
    if codec == 'h264':
        heads = h264_sps(width, height, num, den, timing, pic_structs is not None) + h264_pps()
    else:
        heads = hevc_vps() + hevc_sps(width, height, num, den, timing, pic_structs is not None) + hevc_pps()
    tone = b''.join(struct.pack('>hh', v, v) for v in (int(800 * ((i % 48) / 24.0 - 1.0)) for i in range(240)))
    audio_pts = start
    pg_sets = []
    if pg_at is not None:
        pg_sets = [(start + int(pg_at * 90000), True, 0), (start + int((pg_at + 0.3) * 90000), False, 1)]
    for f in range(frames):
        pts = start + int(round(f * tick))
        if f % gop == 0:
            mux.pat_pmt()
        mux.pcr(pts - 45000)
        while pg_sets and pg_sets[0][0] <= pts + int(tick):
            t, on, number = pg_sets.pop(0)
            for s in pg_display_set(number, on, width if height <= 1080 else 1920, height if height <= 1080 else 1080):
                mux.pes_packets(PID_PG, pes(0xBD, s, t, t - 9000))
        timing_sei = b''
        if pic_structs is not None:
            ps = pic_structs[f % len(pic_structs)]
            timing_sei = h264_pic_timing(ps) if codec == 'h264' else hevc_pic_timing(ps)
        if codec == 'h264':
            if f % gop == 0:
                au = h264_aud(0) + heads + timing_sei + h264_idr(width, height, f // gop)
            else:
                au = h264_aud(1) + timing_sei + h264_p(width, height, f % gop)
            if frame_bytes and len(au) < frame_bytes:
                au += h264_filler(frame_bytes - len(au))
        else:
            au = heads + timing_sei + hevc_idr()
        mux.pes_packets(PID_VIDEO, pes(0xE0, au, pts, bounded=False))
        while audio and audio_pts < pts + tick:
            payload = u16(len(tone)) + bytes([(3 << 4) | 1, 1 << 6]) + tone
            mux.pes_packets(PID_AUDIO, pes(0xBD, payload, int(audio_pts)))
            audio_pts += 90000 * 240 / 48000
    return mux.finish()


def main():
    out = sys.argv[1]
    os.makedirs(out, exist_ok=True)
    made = []
    for name, fps, size in (('23976', (24000, 1001), (1920, 1080)), ('24', (24, 1), (1920, 1080)),
                            ('25', (25, 1), (1920, 1080)), ('50', (50, 1), (1280, 720)),
                            ('5994', (60000, 1001), (1280, 720))):
        made.append(('h264-' + name, clip('h264', 4.5, fps, size, byte_rate=3.2e6, audio=True, pg_at=4.0)))
    made.append(('h264-novui', clip('h264', 0.5, (24000, 1001), (1920, 1080), timing=False)))
    made.append(('h264-double', clip('h264', 0.5, (60000, 1001), (1280, 720), pic_structs=[7, 8])))
    made.append(('h264-picframe', clip('h264', 0.5, (24000, 1001), (1920, 1080), pic_structs=[0])))
    made.append(('h264-topbottom', clip('h264', 0.5, (24000, 1001), (1920, 1080), pic_structs=[3])))
    made.append(('h264-field', field_clip()))
    made.append(('hevc-23976', clip('hevc', 3.0, (24000, 1001), (3840, 2160))))
    made.append(('hevc-50', clip('hevc', 3.0, (50, 1), (3840, 2160))))
    made.append(('hevc-novui', clip('hevc', 0.5, (24000, 1001), (3840, 2160), timing=False)))
    made.append(('hevc-double', clip('hevc', 0.5, (60000, 1001), (3840, 2160), pic_structs=[7, 8])))
    made.append(('hevc-field', clip('hevc', 0.5, (24000, 1001), (3840, 2160), pic_structs=[1, 2])))
    made.append(('hevc-picframe', clip('hevc', 0.5, (24000, 1001), (3840, 2160), pic_structs=[0])))
    for name, data in made:
        with open(os.path.join(out, name + '.m2ts'), 'wb') as f:
            f.write(data)
        print('%s.m2ts %d bytes' % (name, len(data)))


if __name__ == '__main__':
    main()
