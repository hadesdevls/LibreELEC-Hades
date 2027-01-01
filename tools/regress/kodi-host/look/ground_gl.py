#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The shader of the backgrounds that are drawn (system/shaders/GLES/2.0/gles_hades_ground.frag), run by Mesa in software
# (llvmpipe) with no screen: each background is built in all the ways in which Kodi builds it, and is drawn at 1920x1080 in
# the lights of the look as it comes, on what a screen has of 8 bits and with enough bits to see what it should be.
#   - there is no step to see: the mean of each square of 8 x 8 dots is what it should be to less than a fifth of a step,
#     also with the interface on an HDR screen, where white is far below the most it can show. Without the pattern of half
#     a step the squares are up to half a step away, which is what is seen as bands on a dark OLED: that is tried too
#   - two frames are the same: the pattern stands still
#   - the six are not one another, and none is a flat colour
#   - a drawing of Estuary over one of them is seen, and does not shine more than the light of the theme, for which the
#     letters over it were measured
# usage: ground_gl.py <the shader>     Prints FAIL lines and "N checks, M failed".
import ctypes
import itertools
import sys

import numpy as np

WIDE, HIGH = 1920, 1080
GROUNDS = {2: 'glow', 3: 'slope', 4: 'crown', 5: 'horizon', 6: 'curtains', 7: 'dusk', 8: 'plain'}
#: where nothing shines, and the two lights (HADES_PALETTE::LightsOf() of the look as it comes)
LIGHTS = {b'm_ground': (8, 8, 10), b'm_light': (28, 39, 61), b'm_second': (47, 29, 14)}
VERTEX = b'''#version 100
attribute vec2 place; varying vec4 m_cord0; varying vec4 m_cord1;
void main() { m_cord0 = vec4(place * 0.5 + 0.5, 0.0, 1.0); m_cord0.y = 1.0 - m_cord0.y; m_cord1 = m_cord0;
gl_Position = vec4(place, 0.0, 1.0); }'''
EGL, GL = ctypes.CDLL('libEGL.so.1'), ctypes.CDLL('libGLESv2.so.2')
for call in ('eglGetPlatformDisplay', 'eglCreateContext'):
    getattr(EGL, call).restype = ctypes.c_void_p
EGL.eglGetPlatformDisplay.argtypes = [ctypes.c_uint, ctypes.c_void_p, ctypes.c_void_p]
EGL.eglInitialize.argtypes = [ctypes.c_void_p] * 3
EGL.eglCreateContext.argtypes = [ctypes.c_void_p] * 4
EGL.eglMakeCurrent.argtypes = [ctypes.c_void_p] * 4
GL.glUniform1f.argtypes = [ctypes.c_int, ctypes.c_float]
GL.glUniform2f.argtypes = [ctypes.c_int] + [ctypes.c_float] * 2
GL.glUniform3f.argtypes = [ctypes.c_int] + [ctypes.c_float] * 3
GL.glUniform4f.argtypes = [ctypes.c_int] + [ctypes.c_float] * 4
GL.glTexSubImage2D.argtypes = [ctypes.c_uint] + [ctypes.c_int] * 5 + [ctypes.c_uint] * 2 + [ctypes.c_char_p]
checks = failed = 0


def check(right, said):
    global checks, failed
    checks += 1
    if not right:
        failed += 1
        print('FAIL: ' + said)


def context():
    display = EGL.eglGetPlatformDisplay(0x31DD, None, None)  # EGL_PLATFORM_SURFACELESS_MESA
    if not display or not EGL.eglInitialize(display, None, None) or not EGL.eglBindAPI(0x30A0):
        return False
    made = EGL.eglCreateContext(display, None, None, (ctypes.c_int * 3)(0x3098, 3, 0x3038))
    return bool(made) and bool(EGL.eglMakeCurrent(display, None, None, made))


def program(text, defines):
    version, rest = text.split('#version 100', 1)
    source = '#version 100\n' + ''.join(f'#define {d}\n' for d in defines) + rest
    made = GL.glCreateProgram()
    for kind, words in ((0x8B31, VERTEX), (0x8B30, source.encode())):
        shader = GL.glCreateShader(kind)
        GL.glShaderSource(shader, 1, (ctypes.c_char_p * 1)(words), None)
        GL.glCompileShader(shader)
        good = ctypes.c_int()
        GL.glGetShaderiv(shader, 0x8B81, ctypes.byref(good))
        if not good.value:
            said = ctypes.create_string_buffer(2000)
            GL.glGetShaderInfoLog(shader, 2000, None, said)
            print(said.value.decode())
            return 0
        GL.glAttachShader(made, shader)
    GL.glBindAttribLocation(made, 0, b'place')
    GL.glLinkProgram(made)
    GL.glGetProgramiv(made, 0x8B82, ctypes.byref(good))
    return made if good.value else 0


def drawn(what, deep, step, peak, grey=None):
    """What the program draws: in steps of 8 bits. deep: with enough bits to tell what it should be. grey: that of
    the drawing over it"""
    texture, frame = ctypes.c_uint(), ctypes.c_uint()
    GL.glGenTextures(1, ctypes.byref(texture))
    GL.glBindTexture(0x0DE1, texture)
    GL.glTexStorage2D(0x0DE1, 1, 0x8814 if deep else 0x8058, WIDE, HIGH)  # RGBA32F, RGBA8
    GL.glGenFramebuffers(1, ctypes.byref(frame))
    GL.glBindFramebuffer(0x8D40, frame)
    GL.glFramebufferTexture2D(0x8D40, 0x8CE0, 0x0DE1, texture, 0)
    if GL.glCheckFramebufferStatus(0x8D40) != 0x8CD5:
        sys.exit('FAIL: nothing to draw on')
    GL.glViewport(0, 0, WIDE, HIGH)
    GL.glDisable(0x0BD0)  # (the pattern is of the shader, and not one that the driver adds)
    GL.glUseProgram(what)
    at = lambda name: GL.glGetUniformLocation(what, name)
    for name, colour in LIGHTS.items():
        GL.glUniform3f(at(name), *(c / 255 for c in colour))
    GL.glUniform2f(at(b'm_shape'), WIDE / HIGH, step)
    GL.glUniform4f(at(b'm_unicol'), 1, 1, 1, 1)
    if grey is not None:
        over = ctypes.c_uint()
        GL.glGenTextures(1, ctypes.byref(over))
        GL.glBindTexture(0x0DE1, over)
        GL.glTexStorage2D(0x0DE1, 1, 0x8058, 1, 1)
        GL.glTexSubImage2D(0x0DE1, 0, 0, 0, 1, 1, 0x1908, 0x1401, bytes((grey, grey, grey, 255)))
        GL.glTexParameteri(0x0DE1, 0x2801, 0x2600)
        GL.glUniform3f(at(b'm_pattern'), 40 / 255, 255 / 160, 1)  # (its dark is 40, and its light 200)
    GL.glUniform1f(at(b'm_sdrPeak'), peak)
    corners = (ctypes.c_float * 8)(-1, -1, 1, -1, -1, 1, 1, 1)
    GL.glVertexAttribPointer(0, 2, 0x1406, 0, 0, corners)
    GL.glEnableVertexAttribArray(0)
    GL.glDrawArrays(5, 0, 4)
    out = np.empty((HIGH, WIDE, 4), np.float32 if deep else np.uint8)
    GL.glReadPixels(0, 0, WIDE, HIGH, 0x1908, 0x1406 if deep else 0x1401, out.ctypes.data_as(ctypes.c_void_p))
    if GL.glGetError():
        sys.exit('FAIL: OpenGL told an error')
    GL.glDeleteFramebuffers(1, ctypes.byref(frame))
    GL.glDeleteTextures(1, ctypes.byref(texture))
    return out[..., :3].astype(np.float64) * (255 if deep else 1)


def squares(picture):
    return picture[:HIGH // 8 * 8].reshape(HIGH // 8, 8, WIDE // 8, 8, 3).mean((1, 3))


if not context():
    sys.exit('FAIL: there is no OpenGL ES here')
GL.glVertexAttribPointer.argtypes = [ctypes.c_uint, ctypes.c_int, ctypes.c_uint, ctypes.c_ubyte, ctypes.c_int, ctypes.c_void_p]
text = open(sys.argv[1], encoding='utf-8').read()
seen = {}
for ground, name in GROUNDS.items():
    for ways in itertools.product((None, 'HADES_PATTERN 1'), (None, 'HADES_MASK 1'),
                                  (None, 'KODI_LIMITED_RANGE 1\n#define KODI_LIMITED_SCALE 0.859\n#define KODI_LIMITED_BLACK 0.0627'),
                                  (None, 'KODI_TRANSFER_PQ 1')):
        check(program(text, [f'HADES_GROUND {ground}', *filter(None, ways)]), f'{name} is not built with {ways}')
    if ground == 8:
        continue
    for peak, defines in ((1, ()), (0.58, ('KODI_TRANSFER_PQ 1',))):  # (0.58: 203 nits in the curve of HDR)
        made = program(text, [f'HADES_GROUND {ground}', *defines])
        if not made:
            continue
        right = drawn(made, True, 0, peak)
        real = drawn(made, False, 1 / 255, peak)
        bare = drawn(made, False, 0, peak)
        # (a step is seen where the colour changes slowly: less than one in the whole square)
        dots = right[:HIGH // 8 * 8].reshape(HIGH // 8, 8, WIDE // 8, 8, 3)
        smooth = dots.max((1, 3)) - dots.min((1, 3)) < 1
        away, before = ((np.abs(squares(p) - squares(right)) * smooth).max() for p in (real, bare))
        where = f'{name}{", in HDR" if defines else ""}'
        print(f'{where:18} most away from what it should be: {away:.3f} of a step (without the pattern {before:.3f})')
        check(away < 0.2, f'{where}: {away:.3f} of a step can be seen')
        check(smooth.mean() > 0.8, f'{where}: only {smooth.mean():.2f} of it is slow')
        check(before > 0.4, f'{where}: the steps that the pattern hides are not measured ({before:.3f})')
        check(np.array_equal(real, drawn(made, False, 1 / 255, peak)), f'{where}: the pattern moves')
        check(right.max() - right.min() > 14 * peak, f'{where}: a flat colour')
        if not defines:
            seen[name] = right
over = program(text, ['HADES_GROUND 2', 'HADES_PATTERN 1'])
dark, middle, light, white = (drawn(over, True, 0, 1, grey) for grey in (40, 120, 200, 255))
check(np.abs(light - np.array(LIGHTS[b'm_light'])).max() < 0.1, 'the light of a drawing is not that of the theme')
check(np.abs(white - light).max() < 0.1, 'a drawing shines more than the light of the theme')
check((middle - dark).max((0, 1)).min() > 8 and (light >= middle - 0.1).all(), 'a drawing is not seen')
for (a, first), (b, other) in itertools.combinations(seen.items(), 2):
    check(np.abs(first - other).mean() > 0.8, f'{a} and {b} are the same')
print(f'the backgrounds: {checks} checks, {failed} failed')
sys.exit(1 if failed else 0)
