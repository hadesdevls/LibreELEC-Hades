/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * Hades: the bridge's copy moved to the other eye of a window split between the eyes (tools/dvbridge/dvbridge_gl_pack.c,
 * dvbridge_gl_copy_moved(): CDVBridgeGLES::CopyConversion() for a 2D video in the right eye of Kodi's GUI side by
 * side or top and bottom, as for AR glasses), on the software GPU, into an 8-bit window that is flipped as Kodi's is:
 *  1. not moved: the same bytes as dvbridge_gl_copy_area(), everywhere in the window;
 *  2. moved right (side by side) and down (top and bottom): each pixel of the area is the texel it was moved from,
 *     the area's pixels that the picture does not cover are black, and nothing outside the area is written;
 *  3. a picture moved out of the window, or from out of it: nothing is copied (false).
 * usage: copy_moved_test     (EGL surfaceless, OpenGL ES 3.1; each failure prints FAIL)
 */
#include "dvbridge_gl_pack.h"

#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl31.h>
#include <stdarg.h>
#include <stdio.h>
#include <string.h>

enum { W = 256, H = 128 };

static int checks, failures;
static void check(int ok, const char *fmt, ...)
{
    ++checks;
    if (ok)
        return;
    ++failures;
    va_list ap;
    va_start(ap, fmt);
    printf("FAIL: ");
    vprintf(fmt, ap);
    printf("\n");
    va_end(ap);
}

/* the code of each texel: on a level of 8 bits, so that the copy writes it as it is */
static int code_of(int x, int y)
{
    return (x * 3 + y * 5) % 200 + 20;
}

static GLuint fbo, target, picture;
static unsigned char px[W * H * 4];

/* a window filled with a colour that no copy writes (255, 0, 255) */
static void fill(void)
{
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glDisable(GL_SCISSOR_TEST);
    glClearColor(1.0f, 0.0f, 1.0f, 1.0f);
    glClear(GL_COLOR_BUFFER_BIT);
}

static void read_back(unsigned char *out)
{
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, out);
}

/* the pixel at (x, y) from the top left, as the copy is given its rectangles (flipped) */
static const unsigned char *at(const unsigned char *p, int x, int y)
{
    return p + ((H - 1 - y) * W + x) * 4;
}

static int inside(const struct dvbridge_gl_rect *r, int x, int y)
{
    return x >= r->x && x < r->x + r->width && y >= r->y && y < r->y + r->height;
}

/* each pixel of the window: the texel it was moved from inside the picture moved and the area, black in the rest
 * of the area, untouched outside the area; how many are not */
static int wrong_pixels(const struct dvbridge_gl_rect *from, const struct dvbridge_gl_rect *area, int dx, int dy)
{
    const struct dvbridge_gl_rect moved = {from->x + dx, from->y + dy, from->width, from->height};
    int wrong = 0;
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            const unsigned char *p = at(px, x, y);
            if (!inside(area, x, y))
                wrong += p[0] != 255 || p[1] != 0 || p[2] != 255;
            else if (inside(&moved, x, y)) {
                const int want = code_of(x - dx, y - dy);
                wrong += p[0] != want || p[1] != want || p[2] != want;
            } else
                wrong += p[0] != 0 || p[1] != 0 || p[2] != 0;
        }
    return wrong;
}

int main(void)
{
    EGLDisplay dpy = EGL_NO_DISPLAY;
    PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    if (get)
        dpy = get(0x31DD, EGL_DEFAULT_DISPLAY, NULL);
    EGLint major, minor, n = 0;
    EGLConfig cfg;
    const EGLint cfgAttr[] = {EGL_RENDERABLE_TYPE, EGL_OPENGL_ES3_BIT, EGL_SURFACE_TYPE, EGL_PBUFFER_BIT, EGL_NONE};
    const EGLint ctxAttr[] = {EGL_CONTEXT_MAJOR_VERSION, 3, EGL_CONTEXT_MINOR_VERSION, 1, EGL_NONE};
    const EGLint pbAttr[] = {EGL_WIDTH, 16, EGL_HEIGHT, 16, EGL_NONE};
    if (dpy == EGL_NO_DISPLAY || !eglInitialize(dpy, &major, &minor) || !eglBindAPI(EGL_OPENGL_ES_API) ||
        !eglChooseConfig(dpy, cfgAttr, &cfg, 1, &n) || !n) {
        printf("FAIL: no EGL display of OpenGL ES 3\n");
        return 1;
    }
    EGLContext ctx = eglCreateContext(dpy, cfg, EGL_NO_CONTEXT, ctxAttr);
    EGLSurface pb = eglCreatePbufferSurface(dpy, cfg, pbAttr);
    if (ctx == EGL_NO_CONTEXT || pb == EGL_NO_SURFACE || !eglMakeCurrent(dpy, pb, pb, ctx)) {
        printf("FAIL: no OpenGL ES 3.1 context\n");
        return 1;
    }
    struct dvbridge_gl_copier *c = dvbridge_gl_copier_create();
    if (!c) {
        printf("FAIL: no copier\n");
        return 1;
    }
    /* the picture: a window-sized texture, its rows from the top as the bridge's picture is */
    static float tex[W * H * 4];
    for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) {
            float *t = tex + (y * W + x) * 4;
            t[0] = t[1] = t[2] = (float)code_of(x, y) / 255.0f;
            t[3] = 1.0f;
        }
    glGenTextures(1, &picture);
    glBindTexture(GL_TEXTURE_2D, picture);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA32F, W, H);
    glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, W, H, GL_RGBA, GL_FLOAT, tex);
    glGenFramebuffers(1, &fbo);
    glGenTextures(1, &target);
    glBindTexture(GL_TEXTURE_2D, target);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, target, 0);

    /* 1. not moved: the same bytes as the copy of before */
    static unsigned char before[W * H * 4];
    const struct dvbridge_gl_rect place = {10, 6, 100, 50}, area = {4, 2, 120, 70};
    fill();
    int ok = dvbridge_gl_copy_area(c, picture, fbo, W, H, &place, &area, true, false);
    read_back(before);
    fill();
    ok = ok && dvbridge_gl_copy_moved(c, picture, fbo, W, H, &place, &area, 0, 0, true, false);
    read_back(px);
    check(ok && !memcmp(before, px, sizeof(px)), "not moved: the same bytes as dvbridge_gl_copy_area()");
    check(wrong_pixels(&place, &area, 0, 0) == 0, "not moved: the picture at its place, its area's bands black, the "
                                                  "rest untouched (%d pixels are not)",
          wrong_pixels(&place, &area, 0, 0));

    /* 2. moved: to the right eye of a window side by side (128 = the eye's width), and of one top and bottom
     * (64), its area exactly the picture moved, and an area larger than it (black around) */
    const struct dvbridge_gl_rect from = {16, 8, 96, 48};
    const struct {
        int dx, dy;
        struct dvbridge_gl_rect area;
        const char *what;
    } cases[] = {
        {128, 0, {144, 8, 96, 48}, "side by side: the right eye"},
        {0, 64, {16, 72, 96, 48}, "top and bottom: the bottom eye"},
        {128, 0, {136, 2, 112, 60}, "side by side, the area larger than the picture: black around it"},
        {131, 3, {147, 11, 96, 48}, "moved by an odd amount"},
    };
    for (unsigned i = 0; i < sizeof(cases) / sizeof(*cases); ++i) {
        fill();
        ok = dvbridge_gl_copy_moved(c, picture, fbo, W, H, &from, &cases[i].area, cases[i].dx, cases[i].dy, true,
                                    false);
        read_back(px);
        const int wrong = wrong_pixels(&from, &cases[i].area, cases[i].dx, cases[i].dy);
        check(ok && wrong == 0, "moved (%s): each pixel of the area the texel it was moved from, the rest of the area "
                                "black, nothing outside it written (%d pixels are not; copy %s)",
              cases[i].what, wrong, ok ? "done" : "refused");
    }

    /* 3. out of the window: nothing copied */
    const struct dvbridge_gl_rect whole = {0, 0, W, H};
    fill();
    ok = dvbridge_gl_copy_moved(c, picture, fbo, W, H, &from, &whole, 200, 0, true, false);
    read_back(px);
    int touched = 0;
    for (int i = 0; i < W * H; ++i)
        touched += px[i * 4] != 255 || px[i * 4 + 1] != 0 || px[i * 4 + 2] != 255;
    check(!ok && touched == 0, "a picture moved out of the window: refused, nothing written (%d pixels)", touched);
    const struct dvbridge_gl_rect outside = {-8, 0, 32, 32};
    check(!dvbridge_gl_copy_moved(c, picture, fbo, W, H, &outside, &whole, 8, 0, true, false),
          "a picture from out of the window: refused");

    dvbridge_gl_copier_destroy(c);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &target);
    glDeleteTextures(1, &picture);
    printf("%d checks, %d failed\n", checks, failures);
    printf("%s\n", failures ? "COPY-MOVED FAILED" : "COPY-MOVED PASSED");
    return failures ? 1 : 0;
}
