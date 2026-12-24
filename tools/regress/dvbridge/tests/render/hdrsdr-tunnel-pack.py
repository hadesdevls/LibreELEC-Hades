# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# An edit of a copy of hdrsdr_test.c (rg_edit): HDR over the tunnel packed as it is drawn
# (dvbridge_render_plain_packed()) against the same picture drawn and then packed (dvbridge_render_plain() and
# dvbridge_render_pack()), byte for byte. With TUNNEL_PACK=<n> set, after its own checks the test draws the picture
# both ways into an RGBA8 target full of another value: whole, in a place with bars, a part of it at its own size, and
# whole with the edges of its chroma cleaned, in both orders of the rows, with the state that Kodi's GUI leaves; what does
# not fit is refused, a scaled picture among it (its samples fall a hair apart in the two ways: up to one byte in a
# thousand comes out different). Then <n> pictures each way: the draws that libplacebo makes for each, and its time on
# this renderer.
BLOCK = r'''  if (getenv("TUNNEL_PACK"))
  {
    struct dvbridge_renderer* t = dvbridge_renderer_create(g.gl->gpu, g.log);
    struct dvbridge_gl_packer* pk = dvbridge_gl_packer_create(PACK_VERTEX, PACK_FRAGMENT);
    Check(t && pk && !dvbridge_render_plain_packs(t, WHOLE) && dvbridge_render_set_tunnel(t, true) &&
              dvbridge_render_plain_packs(t, WHOLE),
          "a renderer whose tunnel is on packs as it draws, and one whose tunnel is off does not");
    GLuint col = 0, fbo = 0;
    glGenTextures(1, &col);
    glBindTexture(GL_TEXTURE_2D, col);
    glTexStorage2D(GL_TEXTURE_2D, 1, GL_RGBA8, W, H);
    glBindTexture(GL_TEXTURE_2D, 0);
    glGenFramebuffers(1, &fbo);
    glBindFramebuffer(GL_FRAMEBUFFER, fbo);
    glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, col, 0);
    pl_tex out = pl_opengl_wrap(g.gl->gpu, pl_opengl_wrap_params(.framebuffer = fbo, .width = W, .height = H,
                                                                 .iformat = GL_RGBA8));
    uint8_t* two = malloc((size_t)W * H * 4);
    uint8_t* one = malloc((size_t)W * H * 4);
    Check(out && two && one, "the output of the tunnel");
    const struct { const char* name; struct dvbridge_view v; int edges; } views[] = {
        {"whole", WHOLE, 0},
        {"with bars", {0, 280, W, 1880, 0, 280, W, 1600}, 0},
        {"a part of it at an odd row", {101, 58, 2649, 1492, 646, 363, 2548, 1434}, 0},
        {"whole, the edges of its chroma cleaned", WHOLE, 1},
    };
    for (unsigned i = 0; i < sizeof(views) / sizeof(*views); ++i)
      for (int flip = 1; flip >= 0; --flip)
      {
        long differ = -1;
        int ok = 1;
        dvbridge_render_set_chroma_edges(t, views[i].edges);
        for (int way = 0; way < 2; ++way)
        {
          glBindFramebuffer(GL_FRAMEBUFFER, fbo);
          glDisable(GL_SCISSOR_TEST);
          glClearColor(0.2f, 0.4f, 0.6f, 0.0f);
          glClear(GL_COLOR_BUFFER_BIT);
          // as Kodi's GUI leaves it
          glEnable(GL_SCISSOR_TEST);
          glScissor(100, 100, 300, 200);
          glEnable(GL_BLEND);
          glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
          glEnable(GL_DITHER);
          ok = ok && (way ? dvbridge_render_plain_packed(t, &b.frame, &plain, views[i].v, out, flip) &&
                                dvbridge_render_tunnel(t) && !dvbridge_render_texture(t) && dvbridge_render_commit(t) &&
                                !dvbridge_render_pack(t, pk, fbo, W, H, flip, DVBRIDGE_COVER_NONE)
                          : dvbridge_render_plain(t, &b.frame, &plain, views[i].v, W, H) &&
                                dvbridge_render_pack(t, pk, fbo, W, H, flip, DVBRIDGE_COVER_NONE));
          glDisable(GL_SCISSOR_TEST);
          glDisable(GL_BLEND);
          glBindFramebuffer(GL_FRAMEBUFFER, fbo);
          glPixelStorei(GL_PACK_ALIGNMENT, 1);
          glReadPixels(0, 0, W, H, GL_RGBA, GL_UNSIGNED_BYTE, way ? one : two);
        }
        ok = ok && glGetError() == GL_NO_ERROR;
        if (ok)
        {
          differ = 0;
          for (size_t p = 0; p < (size_t)W * H * 4; ++p)
            differ += one[p] != two[p];
        }
        printf("tunnel pack: %s, %s row first: %ld of %d bytes differ\n", views[i].name, flip ? "last" : "first", differ,
               W * H * 4);
        Check(ok && !differ, "packed as it is drawn, the bytes of the picture drawn and then packed");
      }
    // what does not fit draws nothing, and leaves nothing to present
    dvbridge_render_set_chroma_edges(t, 0);
    struct dvbridge_view odd = {0, 0, 1920, 1080, 1, 0, 1920, 1080}, narrow = {0, 0, 1919, 1080, 0, 0, 1919, 1080},
                         beyond = {0, 0, 1920, 1080, 1922, 0, 1920, 1080}, scaled = {0, 0, 1920, 1080, 0, 0, W, H},
                         between = {0.5f, 0, 1920.5f, 1080, 0, 0, 1920, 1080};
    Check(!dvbridge_render_plain_packed(t, &b.frame, &plain, odd, out, true) && !dvbridge_render_commit(t) &&
              !dvbridge_render_plain_packed(t, &b.frame, &plain, narrow, out, true) &&
              !dvbridge_render_plain_packed(t, &b.frame, &plain, beyond, out, true) &&
              !dvbridge_render_plain_packed(t, &b.frame, &plain, scaled, out, true) &&
              !dvbridge_render_plain_packed(t, &b.frame, &plain, between, out, true) &&
              !dvbridge_render_plain_packed(t, &b.frame, &plain, WHOLE, NULL, true) &&
              !dvbridge_render_plain_packed(t, &b.frame, NULL, WHOLE, out, true) && dvbridge_render_not_drawn(t),
          "an odd column or width, a place outside the raster, a scaled picture, no target or no colour: refused");
    // a picture drawn the other way after one packed at once is whole, and its repeat takes it
    dvbridge_render_set_picture(t, 7);
    int again = dvbridge_render_plain_packed(t, &b.frame, &plain, WHOLE, out, true);
    dvbridge_render_set_picture(t, 7);
    again = again && dvbridge_render_plain(t, &b.frame, &plain, WHOLE, W, H) && !dvbridge_render_reused(t) &&
            dvbridge_render_pack(t, pk, fbo, W, H, true, DVBRIDGE_COVER_NONE);
    dvbridge_render_set_picture(t, 7);
    again = again && dvbridge_render_plain(t, &b.frame, &plain, WHOLE, W, H) && dvbridge_render_reused(t) &&
            dvbridge_render_pack(t, pk, fbo, W, H, true, DVBRIDGE_COVER_NONE);
    Check(again, "the same picture again after it, the other way: drawn, and then taken as it is");
    const int n = atoi(getenv("TUNNEL_PACK"));
    for (int way = 0; n > 0 && way < 2; ++way)
    {
      double* ms = calloc((size_t)n, sizeof(double));
      int ok = 1;
      for (int i = -2; i < n; ++i)
      {
        glFinish();
        if (!i)
          g_draws = 0;
        const double start = NowMs();
        ok = ok && (way ? dvbridge_render_plain_packed(t, &b.frame, &plain, WHOLE, out, true)
                        : dvbridge_render_plain(t, &b.frame, &plain, WHOLE, W, H) &&
                              dvbridge_render_pack(t, pk, fbo, W, H, true, DVBRIDGE_COVER_NONE));
        glFinish();
        if (i >= 0)
          ms[i] = NowMs() - start;
      }
      qsort(ms, (size_t)n, sizeof(double), CmpDouble);
      printf("tunnel pack: %s: %d pictures, median %.1f ms, %.0f draws of libplacebo a picture%s\n",
             way ? "at once" : "in two", n, ms[n / 2], (double)g_draws / n, way ? "" : " and the packing");
      Check(ok, way ? "timed, packed as they are drawn" : "timed, drawn and then packed");
      free(ms);
    }
    free(one);
    free(two);
    pl_tex_destroy(g.gl->gpu, &out);
    glDeleteFramebuffers(1, &fbo);
    glDeleteTextures(1, &col);
    dvbridge_gl_packer_destroy(pk);
    dvbridge_renderer_destroy(t);
  }
  dvbridge_gl_frame_release(&b);
'''
COUNT = r'''static unsigned g_draws; // the draws and dispatches of libplacebo
static void (*g_draw)(GLenum, GLint, GLsizei);
static void (*g_dispatch)(GLuint, GLuint, GLuint);
static void CountDraw(GLenum mode, GLint first, GLsizei count)
{
  ++g_draws;
  g_draw(mode, first, count);
}
static void CountDispatch(GLuint x, GLuint y, GLuint z)
{
  ++g_draws;
  g_dispatch(x, y, z);
}
static pl_voidfunc_t Proc(const char* name)
{
  if (!strcmp(name, "glDrawArrays"))
  {
    g_draw = (void (*)(GLenum, GLint, GLsizei))eglGetProcAddress(name);
    return (pl_voidfunc_t)CountDraw;
  }
  if (!strcmp(name, "glDispatchCompute"))
  {
    g_dispatch = (void (*)(GLuint, GLuint, GLuint))eglGetProcAddress(name);
    return (pl_voidfunc_t)CountDispatch;
  }
  return (pl_voidfunc_t)eglGetProcAddress(name);
}

int main(int argc, char** argv)
'''
PAIRS = [
    ('int main(int argc, char** argv)\n', COUNT),
    ('.get_proc_addr = (pl_voidfunc_t (*)(const char*))eglGetProcAddress', '.get_proc_addr = Proc'),
    ('#include "dvbridge_render.h"\n', '#include "dvbridge_render.h"\n#include "dvbridge_gl_pack.h"\n#include "pack_sources.h"\n'),
    ('  dvbridge_gl_frame_release(&b);\n', BLOCK),
]
