// SPDX-License-Identifier: GPL-2.0-or-later
// Copyright (C) 2026 LibreELEC Hades
//
// LibreELEC Hades, TEST ONLY: libplacebo's renderer on a GPU that refuses every shader (libplacebo-9998), as a driver
// may refuse one of them: a picture as it is, one deinterlaced, one debanded, one with its film grain, and each of them
// frame after frame. The renderer says that the frame was not drawn and goes on. An image was left with the texture from
// before the pass and a shader too, which the next use of it takes for an error of the program: Kodi ended there. And the
// shader of each refused frame was never given back. Also a picture halved as it is read (libplacebo-9999), with a chroma
// scaled up in a pass of its own and with one that the GPU's filter scales up, and one with error diffusion. The GPU is
// libplacebo's dummy one, which draws nothing.
// usage: refused_pass_test (build: gcc -I<prefix>/include refused_pass_test.c <prefix>/lib/libplacebo.a -lstdc++ -lm)
#include <malloc.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/wait.h>
#include <unistd.h>

#include <libplacebo/dummy.h>
#include <libplacebo/renderer.h>

static pl_tex Texture(pl_gpu gpu, int w, int h, int comps)
{
    pl_fmt f = pl_find_fmt(gpu, PL_FMT_UNORM, comps, 8, 8,
                           PL_FMT_CAP_SAMPLEABLE | PL_FMT_CAP_RENDERABLE | PL_FMT_CAP_LINEAR);
    return f ? pl_tex_create(gpu, pl_tex_params(.w = w, .h = h, .format = f, .sampleable = true, .renderable = true,
                                                .host_writable = true))
             : NULL;
}

// 0: every frame said not to be drawn, and nothing kept of them; 1: drawn; 2: no textures; 3: memory kept
static int Frames(const char *what)
{
    pl_log log = pl_log_create(PL_API_VER, NULL);
    pl_gpu gpu = pl_gpu_dummy_create(log, NULL);
    pl_renderer rr = pl_renderer_create(log, gpu);
    pl_tex t[6] = {Texture(gpu, 64, 64, 1), Texture(gpu, 32, 32, 1), Texture(gpu, 32, 32, 1), Texture(gpu, 128, 128, 4),
                   Texture(gpu, 32, 32, 2), Texture(gpu, 128, 128, 4)};
    for (int i = 0; i < 6; i++) {
        if (!t[i])
            return 2;
    }

    struct pl_render_params params = pl_render_default_params;
    struct pl_frame from = {.num_planes = 3, .repr = pl_color_repr_hdtv, .color = pl_color_space_bt709};
    for (int i = 0; i < 3; i++)
        from.planes[i] = (struct pl_plane) {.texture = t[i], .components = 1, .component_mapping = {i}};
    struct pl_frame to = {.num_planes = 1, .repr = pl_color_repr_rgb, .color = pl_color_space_monitor};
    to.planes[0] = (struct pl_plane) {.texture = t[3], .components = 4, .component_mapping = {0, 1, 2, 3}};

    enum pl_halved halved = PL_HALVED_IN_READER;
    static const uint8_t low[1] = {0}, high[1] = {255};
    static const int16_t model[1][6] = {{60, 8, 8, 0, 0, 0}};
    if (!strcmp(what, "deinterlaced")) {
        from.field = from.first_field = PL_FIELD_TOP;
        params.deinterlace_params = &pl_deinterlace_default_params;
    } else if (!strcmp(what, "debanded")) {
        params.deband_params = &pl_deband_default_params;
    } else if (!strncmp(what, "halved", 6)) {
        to.crop = (pl_rect2df) {0, 0, 32, 64};
        params.halve_in_reader = true;
        params.halved = &halved;
        if (strcmp(what, "halved"))
            params.plane_upscaler = &pl_filter_bilinear;
        // (one plane of chroma: two are merged first, by a pass that is refused before any of this)
        from.num_planes = 2;
        from.planes[1] = (struct pl_plane) {.texture = t[4], .components = 2, .component_mapping = {1, 2}};
    } else if (!strcmp(what, "diffused")) {
        to.repr.bits = (struct pl_bit_encoding) {8, 8, 0};
        params.error_diffusion = &pl_error_diffusion_floyd_steinberg;
        // (RGB, at its size: the first pass is the one before the diffusion)
        from.num_planes = 1;
        from.repr = pl_color_repr_rgb;
        from.planes[0] = (struct pl_plane) {.texture = t[5], .components = 4, .component_mapping = {0, 1, 2, 3}};
    } else if (!strcmp(what, "grain")) {
        from.film_grain.type = PL_FILM_GRAIN_H274;
        from.film_grain.seed = 1234;
        struct pl_h274_grain_data *g = &from.film_grain.params.h274;
        for (int i = 0; i < 3; i++) {
            g->component_model_present[i] = true;
            g->num_intensity_intervals[i] = 1;
            g->num_model_values[i] = 3;
            g->intensity_interval_lower_bound[i] = low;
            g->intensity_interval_upper_bound[i] = high;
            g->comp_model_value[i] = model;
        }
    }

    size_t before = 0;
    int drawn = 0;
    for (int i = 0; i < 1100; i++) {
        pl_renderer_reset_errors(rr, NULL); // each frame asks for everything again
        drawn += pl_render_image(rr, &from, &to, &params);
        if (i == 99)
            before = mallinfo2().uordblks;
    }
    // (a few allocations of the lists it keeps may still grow)
    const long kept = ((long) mallinfo2().uordblks - (long) before) / 1000;
    pl_renderer_destroy(&rr);
    for (int i = 0; i < 6; i++)
        pl_tex_destroy(gpu, &t[i]);
    pl_gpu_dummy_destroy(&gpu);
    pl_log_destroy(&log);
    return halved != PL_HALVED_IN_READER ? 2 : drawn ? 1 : kept > 64 ? 3 : 0;
}

int main(void)
{
    static const char *const what[] = {"as-it-is", "deinterlaced", "debanded", "grain", "halved", "halved-bilinear",
                                       "diffused"};
    int failed = 0;
    for (int i = 0; i < 7; i++) {
        int status = 0;
        fflush(stdout);
        const pid_t child = fork();
        if (!child)
            _exit(Frames(what[i]));
        waitpid(child, &status, 0);
        const char *said = WIFSIGNALED(status)       ? "the program ended there"
                           : WEXITSTATUS(status) == 0 ? NULL
                           : WEXITSTATUS(status) == 3 ? "something of each frame is never given back"
                           : WEXITSTATUS(status) == 1 ? "a frame said to be drawn"
                                                      : "the test could not be made";
        printf("%s: %s: %s\n", said ? "FAIL" : "ok", what[i], said ? said : "1100 frames refused, and it goes on");
        failed += said != NULL;
    }
    printf(failed ? "FAILED: %d failed\n" : "PASSED: %d failed\n", failed);
    return failed != 0;
}
