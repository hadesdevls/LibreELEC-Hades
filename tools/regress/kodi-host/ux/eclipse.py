#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
"""eclipse.py <Kodi source>: the light of the screensaver of Hades, and that no point of the screen stays lit.

Its shader (gles_hades_eclipse.frag) is run by Mesa in software with no screen, and guilib/HadesEclipse.h says where it
is at each moment of three hours. With the letters of the time, which are the brightest that stays in its middle, as a
block. Each of the changes listed below must make the same checks fail."""
from concurrent.futures import ProcessPoolExecutor
from pathlib import Path
import ctypes
import itertools
import os
import re
import subprocess
import sys
import tempfile

import numpy as np

SHADER, PLACE, WINDOW = 'system/shaders/GLES/2.0/gles_hades_eclipse.frag', 'xbmc/guilib/HadesEclipse.h', 'xbmc/windows/GUIWindowHadesSaver.cpp'
CHANGES = (
    (SHADER, 'float edge = smoothstep(1.0 - m_shape.y, 1.0 + m_shape.y, r);', 'float edge = 1.0;'),
    (SHADER, 'float end = 1.0 - smoothstep(0.45, 1.0, r / reach);', 'float end = 1.0;'),
    (SHADER, '(0.05 + 0.15 * ray * ray)', '(0.05 + 0.60 * ray * ray)'),
    (SHADER, 'exp(-away * 52.0)', 'exp(-away * 1.0)'),
    (SHADER, 'max(dot(to, m_spark), 0.0)', '1.0'),
    (SHADER, 'float time = m_shape.w;', 'float time = 0.0;'),
    (SHADER, ' * m_unicol', ''),
    (SHADER, 'rgb.rgb *= m_sdrPeak;', ''),
    (SHADER, 'rgb.rgb += KODI_LIMITED_BLACK;', ''),
    (SHADER, '* m_shape.z * lit', '* 0.0 * lit'),
    (SHADER, 'm_light * near', 'vec3(near)'),
    (PLACE, 'seconds / 541 + from', 'seconds / 54100 + from'),
    (PLACE, 'seconds / 353 + from * 1.618', 'seconds / 541 + from'),
    (PLACE, '205 * Sway', '20 * Sway'),
    (PLACE, '610 * Sway', '900 * Sway'),
    (PLACE, 'std::asin(SOFT * std::sin(2 * std::numbers::pi * turns)) / std::asin(SOFT)', 'std::sin(2 * std::numbers::pi * turns)'),
    (PLACE, '-std::cos(turn)', 'std::cos(turn)'),
    (WINDOW, 'TIME_COLOR = 0x60FFFFFF', 'TIME_COLOR = 0xFFFFFFFF'),
)
R = 435  # what is drawn around its middle, in pixels of 1920 x 1080
HOURS = 3
GL = EGL = None


def draw(source, defines=(), minutes=20.0, time=100.0, level=1.0, peak=1.0, deep=False):
    """What the shader draws, from 0 to 1, or None if it is not a program. deep: what it should be, without the pattern
    that hides the steps of 8 bits"""
    global GL, EGL
    if GL is None:
        EGL, GL = ctypes.CDLL('libEGL.so.1'), ctypes.CDLL('libGLESv2.so.2')
        for call in ('eglGetPlatformDisplay', 'eglCreateContext'):
            getattr(EGL, call).restype = ctypes.c_void_p
        EGL.eglGetPlatformDisplay.argtypes = [ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p]
        EGL.eglInitialize.argtypes = [ctypes.c_void_p] * 3
        EGL.eglCreateContext.argtypes = EGL.eglMakeCurrent.argtypes = [ctypes.c_void_p] * 4
        for count in range(1, 5):
            getattr(GL, f'glUniform{count}f').argtypes = [ctypes.c_int] + [ctypes.c_float] * count
        display = EGL.eglGetPlatformDisplay(0x31DD, None, None)  # EGL_PLATFORM_SURFACELESS_MESA
        if not display or not EGL.eglInitialize(display, None, None) or not EGL.eglBindAPI(0x30A0):
            sys.exit('FAIL: there is no OpenGL ES here')
        made = EGL.eglCreateContext(display, None, None, (ctypes.c_int * 3)(0x3098, 3, 0x3038))
        if not made or not EGL.eglMakeCurrent(display, None, None, made):
            sys.exit('FAIL: there is no OpenGL ES here')
        GL.glVertexAttribPointer.argtypes = [ctypes.c_uint, ctypes.c_int, ctypes.c_uint, ctypes.c_ubyte, ctypes.c_int, ctypes.c_void_p]
    vertex = b'''#version 100
attribute vec2 place; varying vec4 m_cord0;
void main() { m_cord0 = vec4(place.x * 0.5 + 0.5, 0.5 - place.y * 0.5, 0.0, 1.0); gl_Position = vec4(place, 0.0, 1.0); }'''
    rest = source.split('#version 100', 1)[1]
    text = '#version 100\n' + ''.join(f'#define {define}\n' for define in defines) + rest
    program, good = GL.glCreateProgram(), ctypes.c_int()
    for kind, words in ((0x8B31, vertex), (0x8B30, text.encode())):
        shader = GL.glCreateShader(kind)
        GL.glShaderSource(shader, 1, (ctypes.c_char_p * 1)(words), None)
        GL.glCompileShader(shader)
        GL.glGetShaderiv(shader, 0x8B81, ctypes.byref(good))
        if not good.value:
            return None
        GL.glAttachShader(program, shader)
    GL.glBindAttribLocation(program, 0, b'place')
    GL.glLinkProgram(program)
    size = 2 * R
    texture, frame = ctypes.c_uint(), ctypes.c_uint()
    GL.glGenTextures(1, ctypes.byref(texture))
    GL.glBindTexture(0x0DE1, texture)
    GL.glTexStorage2D(0x0DE1, 1, 0x8814 if deep else 0x8058, size, size)
    GL.glGenFramebuffers(1, ctypes.byref(frame))
    GL.glBindFramebuffer(0x8D40, frame)
    GL.glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, texture, 0)
    GL.glViewport(0, 0, size, size)
    GL.glDisable(0x0BD0)
    GL.glUseProgram(program)
    at = lambda name: GL.glGetUniformLocation(program, name)
    turn = 2 * np.pi * minutes / 60
    GL.glUniform4f(at(b'm_unicol'), level, level, level, 1)
    GL.glUniform4f(at(b'm_shape'), R / 150, 1 / 150, 0 if deep else 1 / 255, time)
    GL.glUniform2f(at(b'm_spark'), np.sin(turn), -np.cos(turn))
    GL.glUniform3f(at(b'm_light'), 1, 214 / 255, 160 / 255)
    GL.glUniform3f(at(b'm_second'), 150 / 255, 160 / 255, 1)
    GL.glUniform1f(at(b'm_sdrPeak'), peak)
    corners = (ctypes.c_float * 8)(-1, -1, 1, -1, -1, 1, 1, 1)
    GL.glVertexAttribPointer(0, 2, 0x1406, 0, 0, corners)
    GL.glEnableVertexAttribArray(0)
    GL.glDrawArrays(5, 0, 4)
    out = np.empty((size, size, 4), np.float32 if deep else np.uint8)
    GL.glReadPixels(0, 0, size, size, 0x1908, 0x1406 if deep else 0x1401, out.ctypes.data_as(ctypes.c_void_p))
    GL.glDeleteFramebuffers(1, ctypes.byref(frame))
    GL.glDeleteTextures(1, ctypes.byref(texture))
    return out[::-1, :, :3].astype(np.float32) / (1 if deep else 255)


def places(header):
    """Where it is each second of three hours, from three places, and where its light comes out at four minutes"""
    with tempfile.TemporaryDirectory() as folder:
        work = Path(folder)
        (work / 'HadesEclipse.h').write_text(header)
        (work / 'at.cpp').write_text('''#include "HadesEclipse.h"
#include <cstdio>
#include <initializer_list>
int main() { using namespace KODI::GUILIB::ECLIPSE;
for (double from : {0.0, 0.27, 0.75}) for (int s = 0; s < %d; ++s) { const Point at = At(s, from); std::printf("%%f %%f\\n", at.x, at.y); }
for (double minute : {0, 15, 30, 45}) { const Point at = Spark(minute); std::printf("%%f %%f\\n", at.x, at.y); } }''' % (HOURS * 3600))
        subprocess.run([os.environ.get('CXX', 'g++'), '-std=c++20', '-O1', 'at.cpp', '-o', 'at'], cwd=work, check=True)
        said = subprocess.run([work / 'at'], capture_output=True, text=True, check=True).stdout
    numbers = np.array([line.split() for line in said.split('\n') if line], float)
    return numbers[:-4].reshape(3, -1, 2), numbers[-4:]


def told(files):
    failed, checks = [], 0

    def check(right, said):
        nonlocal checks
        checks += 1
        if not right:
            failed.append(said)

    source = files[SHADER]
    limited = 'KODI_LIMITED_RANGE 1\n#define KODI_LIMITED_SCALE 0.859\n#define KODI_LIMITED_BLACK 0.0627'
    for ways in itertools.product((None, limited), (None, 'KODI_TRANSFER_PQ 1')):
        check(draw(source, tuple(filter(None, ways))) is not None, f'it is not built with {ways}')
    if failed:
        return failed, checks, ''
    y, x = np.mgrid[0:2 * R, 0:2 * R] + 0.5 - R
    r = np.hypot(x, y)
    real, right = draw(source), draw(source, deep=True)
    check(real[r < 148].max() == 0, 'inside the moon there is light')
    check(real[r > R - 1].max() == 0, 'its light has an end that is seen')
    ring = right.max(2)[(r > 151) & (r < 153)]
    check(ring.min() > 0.08, 'the line of the moon is not seen all around')
    # (a step is seen where the light changes slowly: the mean of each square of 8 x 8 is what it should be)
    squares = lambda picture: picture[:R // 4 * 8, :R // 4 * 8].reshape(R // 4, 8, R // 4, 8, 3) * 255
    dots = squares(right)
    slow = (dots.max((1, 3)) - dots.min((1, 3)) < 1) & (dots.min((1, 3)) > 2)
    away, before = (np.abs((squares(p) - dots).mean((1, 3)))[slow].max() for p in (real, np.round(right * 255) / 255))
    check(slow.sum() > 200 and away < 0.2 < 0.25 < before, f'the steps of something this dark are seen: {away:.2f} of one')
    # (where it comes out: at twenty minutes, below and to the right)
    most = np.unravel_index(right.sum(2).argmax(), r.shape)
    check(right[most][0] > 1.4 * right[most][2], 'the light that comes out is not that of the theme')
    turn = np.arctan2(x[most], -y[most]) / 2 / np.pi * 60
    check(abs(turn - 20) < 1, f'the light comes out at the minute {turn:.0f}, and not at 20')
    check(np.abs(draw(source, time=160, deep=True) - right).max() > 0.05 and np.abs(draw(source, time=101, deep=True) - right).max() < 0.01, 'its rays move, and slowly')
    check(np.abs(draw(source, level=0.5, deep=True) - right / 2).max() < 0.01, 'it does not come little by little')
    check(np.abs(draw(source, ('KODI_TRANSFER_PQ 1',), peak=0.5, deep=True) - right / 2).max() < 0.01, 'on an HDR screen it has more light')
    check(abs(draw(source, (limited,), deep=True)[r < 140].mean() - 0.0627) < 0.001, 'in limited range its black is not black')

    ways, sparks = places(files[PLACE])
    check(np.abs(sparks - [(0, -1), (1, 0), (0, 1), (-1, 0)]).max() < 1e-6, 'its light does not go round with the minutes')
    # The letters of the time, as a block that is lit whole: more than they are
    alpha = int(re.search(r'TIME_COLOR = 0x(..)FFFFFF', files[WINDOW]).group(1), 16) / 255
    signal = right.max(2)
    letters = (np.abs(x) < 105) & (np.abs(y) < 24)
    signal[letters] = alpha
    light = (right ** 2.2).dot([.2126, .7152, .0722])
    light[letters] = 0.3 * alpha ** 2.2
    S = 3
    small = signal.reshape(2 * R // S, S, -1, S).max((1, 3)) > 0.15
    n, W, H = 2 * R // S, 1920 // S, 1080 // S
    longest = worked = 0
    for way in ways:
        check(way.min(0).min() > 151 and way[:, 0].max() < 1920 - 151 and way[:, 1].max() < 1080 - 151, 'the moon leaves the screen')
        check(np.ptp(way[:, 0]) > 1100 and np.ptp(way[:, 1]) > 380, 'it does not go over the whole screen')
        run, best, lit = (np.zeros((H, W), np.float32) for _ in range(3))
        for cx, cy in way:
            x0, y0 = round(cx / S) - n // 2, round(cy / S) - n // 2
            on = np.zeros((H, W), bool)
            on[max(y0, 0):y0 + n, max(x0, 0):x0 + n] = small[max(-y0, 0):H - y0, max(-x0, 0):W - x0]
            run = (run + 1) * on
            np.maximum(best, run, best)
            lit += on
        longest, worked = max(longest, best.max()), max(worked, lit.max() / len(way))
    mean = light.sum() / (1920 * 1080)
    check(mean < 0.0004, f'the screen has {100 * mean:.3f} % of the light of a white one')
    check(signal.max() < 0.95, f'it shines as much as {100 * signal.max():.0f} %')
    check(alpha < 0.45, f'the time shines as much as {100 * alpha:.0f} %')
    check(longest <= 120, f'a point is lit for {longest:.0f} seconds')
    check(worked < 0.06, f'a point is lit {100 * worked:.1f} % of the time')
    return failed, checks, f'light: {100 * mean:.3f} % of a white screen; a point is lit {longest:.0f} s at most, and {100 * worked:.1f} % of the time'


def changed(change):
    files = {name: (Path(sys.argv[1]) / name).read_text() for name in (SHADER, PLACE, WINDOW)}
    if change:
        name, old, new = change
        if files[name].count(old) != 1:
            return [], 0, f'{name}: expected once: {old!r}'
        files[name] = files[name].replace(old, new)
    return told(files)


if __name__ == '__main__':
    with ProcessPoolExecutor(int(os.environ.get('JOBS', 6))) as pool:
        (failed, checks, said), *others = pool.map(changed, (None, *CHANGES))
    if not checks or '-v' in sys.argv:
        print(said)
    for one in failed:
        print('FAIL: ' + one)
    print(f'Eclipse failures: {len(failed)}/{checks}')
    for change, (wrong, _, why) in zip(CHANGES, others):
        if not wrong:
            print(f'NOT SEEN: {change[1]!r} -> {change[2]!r} {why}')
        elif '-v' in sys.argv:
            print(f'{change[2]!r}: {wrong}')
    caught = sum(bool(wrong) for wrong, *_ in others)
    print(f'Changes caught: {caught}/{len(CHANGES)}')
    sys.exit(bool(failed) or caught != len(CHANGES))
