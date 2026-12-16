# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
# Mutants of the serializer, the HDR10+ InfoFrame, the source transport's pass 2 and the pack (mutants.py reads it):
# each takes out one thing that a test of run-dvbridge-meta.sh protects. The expected numbers of failed checks were
# measured on the bridge of the tree they were written for (Kodi with the level 5 rule of DVBRIDGE_SENT_NO_L5), and
# count the test's lines that start with FAIL (its last line, FAILED, among them); "-" is any number above 0.
DIRS = ['tools/dvbridge', 'xbmc/utils', 'xbmc/windowing/gbm']
D = 'tools/dvbridge/'
V = 'xbmc/utils/HDR10PlusVsif.h'
O = 'xbmc/windowing/gbm/HDR10PlusOutput.h'
MUTANTS = [
    # ------------------------------------------------------------------ the serializer (serializer_test.c)
    ('ser-no-reason', D + 'dvbridge_metadata.h',
     [('#define DV_REFUSE(x, why) do { if (!(x)) { d->refused = (why); return false; } } while (0)',
       '#define DV_REFUSE(x, why) do { if (!(x)) { d->refused = ""; return false; } } while (0)')],
     'serializer', '23', 'a refused frame says no reason (an earlier bridge gave none)'),
    # (Hades' own metadata, HDR10+ sent as Dolby Vision and HDR10 or HLG measured: dvbridge_set_own_metadata())
    # (two level 2 blocks for one target: the first sent, the other left out, as a licensed decoder applies them)
    ('ser-l2-repeat-refused', D + 'dvbridge_metadata.h',
     [('            if (repeated) {\n                d->reading.l2_repeated++;\n                continue;\n            }\n',
       '            DV_REFUSE(!repeated, "two level 2 blocks of the same target display");\n')],
     'serializer', '6', 'the rule before: a frame with two level 2 blocks for one target is refused, and two seconds '
     'of them end native output for the video'),
    # (where brighter than mastered starts and how much of its rise it gives: dvbridge_set_brighter_shape())
    ('ser-brighter-shape-above', D + 'dvbridge_gl_pack.h',
     [('    f *= (100 - (int)(held_step * DVBRIDGE_BRIGHTER_HELD_STEP)) / 100.0;\n',
       '    f *= (100 + (int)(held_step * DVBRIDGE_BRIGHTER_HELD_STEP)) / 100.0;\n')],
     'serializer', '5', 'the share of the rise given above the default where some of it is held back: a curve above '
     'the one the option gives at its default'),
    ('ser-l2-repeat-sent', D + 'dvbridge_metadata.h',
     [('            if (repeated) {\n', '            if (false && repeated) {\n')],
     'serializer', '5', 'both level 2 blocks for one target are sent, which ETSI TS 103 572 does not allow'),
    ('ser-own-not-capped', D + 'dvbridge_metadata.h',
     [('            if (d->own_metadata) {\n', '            if (false && d->own_metadata) {\n')],
     'serializer', '6', "Hades' own metadata go out with a level 1 maximum above the source display (a red screen on "
     'some displays in TV-led output)'),
    ('ser-own-not-given', D + 'dvbridge_core.c',
     [('    candidate->state.own_metadata = context->own_metadata;\n', '')],
     'serializer', '6', "no frame is prepared as Hades' own metadata: their level 1 maximum goes out above the source "
     'display'),
    ('ser-own-avg-kept', D + 'dvbridge_metadata.h',
     [('                    if (v[2] > top - 1)\n                        v[2] = top - 1;\n', '')],
     'serializer', '2', "the average of Hades' own metadata lowered to their maximum, not below it as dovi_tool has it"),
    ('ser-cm40-not-kept', D + 'dvbridge_metadata.h',
     [('                d->cm40_dropped = true;\n', '')],
     'serializer', '17', 'after a frame whose v4.0 part could not be carried, the next frames of the stream carry '
     'theirs again (switching between the two mappings from frame to frame)'),
    ('ser-cm40-no-why', D + 'dvbridge_metadata.h',
     [('                d->cm40_why = why;', '                d->cm40_why = NULL;')],
     'serializer', '10', 'the reading does not say why the v4.0 part was left out'),
    ('ser-l5-picture-not-read', D + 'dvbridge_metadata.h',
     [('    const bool picture = fits && d->l5_picture && d->l5_picture_video == d->cm40_video;',
       '    const bool picture = false;')],
     'serializer', '3', 'the level 5 offsets of an HD video measured as its own are read as before: the display is '
     'sent half of its bars'),
    ('ser-refresh-all-ignored', D + 'dvbridge_metadata.h',
     [('(uint8_t)(repeat ? d->previous[1] : refresh || d->refresh_all ? 1 : c->scene_refresh_flag);',
       '(uint8_t)(repeat ? d->previous[1] : refresh ? 1 : c->scene_refresh_flag);')],
     'serializer', '6', 'the switch that sends every frame as the first picture of a scene '
     '(video/dvscenerefreshall) changes nothing: the flag of the RPU goes out'),
    ('ser-refresh-all-not-kept', D + 'dvbridge_metadata.h',
     [('    d->refresh_all = refresh_all;\n', '')],
     'serializer', '2', 'a new stream forgets that switch: its frames go out with the flag of the RPU'),
    # (metadata without a level 1 block, ETSI GS CCM 001 6.2.2: issue #36)
    ('ser-l1-old-rule', D + 'dvbridge_metadata.h',
     [('    DV_REFUSE(l1 <= 1, "two level 1 blocks");\n    d->reading.l1_none = !l1;',
       '    DV_REFUSE(l1 == 1, l1 ? "two level 1 blocks" : "no level 1 block");\n    d->reading.l1_none = !l1;')],
     'serializer', '13', 'the rule before: a frame without a level 1 block is refused (the video went out as HDR10)'),
    ('ser-l1-not-inferred', D + 'dvbridge_metadata.h',
     [('            if (!l12 && !dvbridge_dv_inferred_l1(d, c, count_pos))',
       '            if (false && !dvbridge_dv_inferred_l1(d, c, count_pos))')],
     'serializer', '5', 'a level 5 block of the RPU goes out with no level 1 or 2 block before it, which 6.2.2 does '
     'not allow'),
    ('ser-l1-made-area-not-inferred', D + 'dvbridge_metadata.h',
     [('    if (!area && !dvbridge_dv_made_area(d, taken, count_pos, l12 ? NULL : c))',
       '    if (!area && !dvbridge_dv_made_area(d, taken, count_pos, NULL))')],
     'serializer', '2', 'the level 5 block made for the bars goes out with no level 1 or 2 block before it'),
    # (the same through FFmpeg: a synthetic profile 8.1 stream with level 5 and no level 1, synth81_test.c)
    ('syn-l1-old-rule', D + 'dvbridge_metadata.h',
     [('    DV_REFUSE(l1 <= 1, "two level 1 blocks");\n    d->reading.l1_none = !l1;',
       '    DV_REFUSE(l1 == 1, l1 ? "two level 1 blocks" : "no level 1 block");\n    d->reading.l1_none = !l1;')],
     'synth81', '4', 'the rule before: the pictures of the stream without a level 1 block are refused (it went out '
     'as HDR10)'),
    ('syn-l1-not-inferred', D + 'dvbridge_metadata.h',
     [('            if (!l12 && !dvbridge_dv_inferred_l1(d, c, count_pos))',
       '            if (false && !dvbridge_dv_inferred_l1(d, c, count_pos))')],
     'synth81', '3', 'the level 5 block of the stream goes out with no level 1 block before it, which 6.2.2 does not '
     'allow'),
    # (what is drawn over the picture of a frame presented a frame ahead: issue #40)
    ('ser-cover-measure-keeps-guess', D + 'dvbridge_metadata.h',
     [('    if (cover & DVBRIDGE_DV_COVER_MEASURED)\n        memset(d->guessed_until, 0, sizeof(d->guessed_until));\n',
       '')],
     'serializer', '5', 'a measurement of what is drawn does not let go of the edges supposed before it: the bars '
     'stay in the area 2 s after a subtitle inside the picture'),
    # (issue #40, 2.0: subtitles over a bar after a seek)
    ('ser-subtitles-not-rearmed', D + 'dvbridge_metadata.h',
     [('                rearm |= 1u << j;\n', '                rearm |= 0u;\n')],
     'serializer', '8', 'a seek lets the bar held for subtitles go and arms nothing: the first line after it is held '
     'as anything drawn, the bar let go 2 s after it and taken out again with the next line'),
    ('ser-subtitles-seek-guessed', D + 'dvbridge_metadata.h',
     [('(back || (d->sub_seek && pts - d->last_pts >= DVBRIDGE_DV_SUBTITLE_JUMP))',
       '(back || (pts - d->last_pts >= DVBRIDGE_DV_SUBTITLE_JUMP))')],
     'serializer', '3', 'any jump of 1 s or more between the times of two frames is taken as a seek, told or not: '
     'playback given in frames far apart arms the bar held for subtitles, and the first line after 30 s without one '
     'holds it at once'),
    ('ser-subtitles-seek-any-frame', D + 'dvbridge_metadata.h',
     [('(back || (d->sub_seek && pts - d->last_pts >= DVBRIDGE_DV_SUBTITLE_JUMP))', '(back || d->sub_seek)')],
     'serializer', '5', 'the first frame after a seek is told is its frame, even one chosen before the queue was '
     'emptied (on by a frame): the seek is spent on it, and the first line after the real jump is a first one'),
    ('ser-subtitles-seek-lost-at-commit', D + 'dvbridge_core.c',
     [('    context->state.sub_seek = context->state.sub_seek || seek;\n', '    (void)seek;\n')],
     'serializer', '3', 'a seek told while a frame is prepared is lost with the commit of that frame: the first line '
     'after the real jump is a first one'),
    ('ser-cover-guess-held', D + 'dvbridge_metadata.h',
     [('            if (cover & DVBRIDGE_DV_COVER_GUESS)\n', '            if (false)\n')],
     'serializer', '5', 'supposed edges are held as measured ones (as a frame ahead did before)'),
    ('ser-cover-edge-row', D + 'dvbridge_core.c',
     [('    if (margins[3] && box[3] > 2160 - (int)margins[3])', '    if (margins[3] && box[3] >= 2160 - (int)margins[3])')],
     'serializer', '2', 'a box that ends on the last row of the picture is taken as reaching into the bottom bar'),
    ('ser-guimask-rows-not-turned', D + 'dvbridge_guimask.h',
     [('    const int y0 = height - t1, y1 = height - t0;', '    const int y0 = t0, y1 = t1;')],
     'serializer', '4', 'the rows of the GUI mask taken from the raster\'s top, as the texture has them: what the GUI '
     'draws at the top of the screen is looked for at its bottom'),
    # (the form of the metadata, dvbridge_set_form(), and the matrices of the IPT tunnel)
    ('ser-form-not-by-level', D + 'dvbridge_metadata.h',
     [('    if (d->level_order)\n        DV_REFUSE(dvbridge_dv_order_by_level(d, count_pos),',
       '    if (false)\n        DV_REFUSE(dvbridge_dv_order_by_level(d, count_pos),')],
     'serializer', '4', 'the blocks are never put in the order of their level'),
    ('ser-form-l5-sent', D + 'dvbridge_metadata.h',
     [('            if (d->l5_form == DVBRIDGE_DV_L5_NONE) {\n                d->reading.l5_left_out = true;\n                continue;\n            }',
       '            if (d->l5_form == DVBRIDGE_DV_L5_NONE)\n                d->reading.l5_left_out = true;')],
     'serializer', '4', 'a level 5 block of the RPU is sent where none is to be'),
    ('ser-form-l5-made', D + 'dvbridge_metadata.h',
     [('    if (d->l5_form != DVBRIDGE_DV_L5_PLACED) {\n        d->reading.l5_left_out = true;',
       '    if (d->l5_form == DVBRIDGE_DV_L5_NONE) {\n        d->reading.l5_left_out = true;')],
     'serializer', '3', 'a level 5 block of the place is made where the RPU has none and the form makes none'),
    ('ser-form-l5-placed', D + 'dvbridge_metadata.h',
     [('            if (d->l5_form == DVBRIDGE_DV_L5_AS_GIVEN) {\n                v[0] = e->l5.left_offset;',
       '            if (false) {\n                v[0] = e->l5.left_offset;')],
     'serializer', '2', 'the level 5 block "as in the video" goes out as Hades places it'),
    ('ser-form-l254-kept', D + 'dvbridge_metadata.h',
     [('    wire[1] = 0;\n    return true;',
       '    return true;')],
     'serializer', '4', 'level 254 keeps its dm_version_index where 0 is asked for'),
    ('ser-form-l3-for-v40', D + 'dvbridge_metadata.h',
     [('d->l3_neutral && !rpu_v40 && !d->cm29_only',
       'd->l3_neutral && !d->cm29_only')],
     'serializer', '3', 'the neutral level 3 is added to an RPU of content mapping v4.0 too'),
    ('ser-form-no-l3', D + 'dvbridge_metadata.h',
     [('    if (d->l3_neutral && !rpu_v40',
       '    if (false && d->l3_neutral && !rpu_v40')],
     'serializer', '3', 'the neutral level 3 is never added'),
    ('ser-form-not-kept', D + 'dvbridge_metadata.h',
     [('    d->l5_form = l5_form;\n',
       '')],
     'serializer', '4', 'the form of the level 5 block is lost at a reset (dvbridge_reset())'),
    ('ser-ipt-rpu-matrices', D + 'dvbridge_ipt.h',
     [('#define DVBRIDGE_IPT_YCC {8194, 799, 1681, 8194, -933, 1091, 8194, 267, -5545}',
       '#define DVBRIDGE_IPT_YCC {8192, 799, 1681, 8192, -933, 1091, 8192, 267, -5545}'),
      ('#define DVBRIDGE_IPT_LMS {17080, -348, -348, -348, 17080, -348, -348, -348, 17080}',
       '#define DVBRIDGE_IPT_LMS {17081, -349, -349, -349, 17081, -349, -349, -349, 17081}')],
     'serializer', '3', "the IPT tunnel in the matrices of the RPUs of profile 5 (as before 2026-11), not the licensed core's"),
    # (brighter than mastered in standard output, a choice that is not the most faithful: dvbridge_set_brighter())
    ('ser-bright-pixels-only', D + 'dvbridge_metadata.h',
     [('            if (raised)\n                memcpy(v, bright_l1, sizeof(bright_l1));\n', '')],
     'serializer', '9', 'a scene taken up in its pixels goes with the level 1 block of the video as mastered: the display '
     'is told a brightest below that of the picture'),
    ('ser-bright-l1-only', D + 'dvbridge_core.c',
     [('    if (!candidate || candidate->state.bright[2] <= candidate->state.bright[1])',
       '    if (true)')],
     'serializer', '16', 'the level 1 block of a scene is taken up and its pixels are not (no curve for them)'),
    ('ser-bright-trims-kept', D + 'dvbridge_metadata.h',
     [('    const bool trims_out = d->no_trims || raised;', '    const bool trims_out = d->no_trims;')],
     'serializer', '5', 'the trims of the video, made for the scene as mastered, go with a scene taken up'),
    ('ser-bright-l3-kept', D + 'dvbridge_metadata.h',
     [('            const bool l3_folded = raised && e->level == 3;', '            const bool l3_folded = false;')],
     'serializer', '2', 'the level 3 offsets go with a level 1 block that has them folded in already (added twice)'),
    ('ser-bright-l3-not-read', D + 'dvbridge_metadata.h',
     [('    if (b3) {\n', '    if (false && b3) {\n')],
     'serializer', '9', "the scene's brightest taken from level 1 without the offsets of its level 3 block"),
    ('ser-bright-dark-taken', D + 'dvbridge_gl_pack.h',
     [('    if (s_nits <= from)\n        return', '    if (s_nits <= 0.0)\n        return')],
     'serializer', '5', 'a night or a dark room, its brightest at most 100 cd/m2, is taken up'),
    ('ser-bright-menus', D + 'dvbridge_metadata.h',
     [('    if (d->brighter == DVBRIDGE_DV_BRIGHTER_OFF || d->cm40_menus)',
       '    if (d->brighter == DVBRIDGE_DV_BRIGHTER_OFF)')],
     'serializer', '2', "the menus' Dolby Vision is taken up too"),
    ('ser-bright-no-source-cap', D + 'dvbridge_gl_pack.h',
     [('    if (t > limit) {', '    if (false && t > limit) {')],
     'serializer', '3', 'a scene is taken up above the maximum of the display it was mastered on'),
    ('ser-bright-not-kept', D + 'dvbridge_metadata.h',
     [('    d->brighter = brighter;\n', '')],
     'serializer', '2', 'a new stream (dvbridge_reset()) turns the setting off'),
    # ------------------------------------------------------------------ HDR10+ (hdr10plus_vsif_test.cpp, hdr10plus_test.cpp, hdr10plus_gap_test.cpp)
    ('vsif-by-place', V,
     [('    if (w.distribution_maxrgb[entry].percentage != VSIF_PERCENTAGES[i])\n      return std::nullopt;',
       '    if (false)\n      return std::nullopt;')],
     'vsif', '13', 'the entries of the distribution of maxRGB taken by their places, not by their percentages'),
    ('vsif-sent-last', O,
     [('      if (m_recent[at] == *kernel)\n        return m_recentPayloads[at];',
       '      if (m_recent[at] == *kernel)\n        return m_queued;')],
     'vsif', '2', 'the payload said to be sent is the last one queued, not the one the kernel keeps'),
    ('h10-nothing-queued', O,
     [('    m_queued = payload;\n    m_recent[m_next] = value;', '    m_queued = std::nullopt;\n    m_recent[m_next] = value;')],
     'h10', '7', 'nothing is queued for a frame'),
    ('gap-no-hold', V,
     [('      if (++m_missing < MISSING_MAX)\n        return m_last;', '      if (++m_missing < MISSING_MAX)\n        return std::nullopt;')],
     'gap', '7', 'a picture without metadata in a stream with HDR10+ gets no InfoFrame (the last one is not held)'),
    ('gap-no-overlay', V,
     [('  p[26] = static_cast<uint8_t>(overlay ? (p[26] | 0x80) : (p[26] & ~0x80));',
       '  (void)overlay;\n  p[26] = static_cast<uint8_t>(p[26] & ~0x80);')],
     'gap', '1', 'the graphics overlay flag (PB27) is never set'),
    ('vsif-anchors-cut', V,
     [('  if (w.tone_mapping_flag && w.num_bezier_curve_anchors > 9)\n', '  if (false)\n')],
     'vsif', '3', 'a tone curve of more than nine anchors goes out cut to its first nine'),
    # ------------------------------------------------------------------ the level 1 block of HDR10+ (hdr10plus_l1_test.c)
    ('h10l1-max-from-maxscl', D + 'dvbridge_hdr10plus.c',
     [('    l1->max_measured = code12(es[k - 1]);\n', '    l1->max_measured = code12(pq_from_linear(peak));\n')],
     'h10l1', '3', 'the level 1 maximum is PQ of the highest MaxSCL only: 0 where every MaxSCL is 0 (not given), sent '
     'as 100 cd/m2 whatever the picture'),
    ('h10l1-no-refusal', D + 'dvbridge_hdr10plus.c',
     [('    if (!(vs[k - 1] > 0) && average > 0)\n        return false;\n', '')],
     'h10l1', '1', 'a picture with light and no brightest gets the block of a black picture, and is not measured'),
    ('h10l1-black-refused', D + 'dvbridge_hdr10plus.c',
     [('    if (!(vs[k - 1] > 0) && average > 0)\n', '    if (!(vs[k - 1] > 0))\n')],
     'h10l1', '2', 'a black picture (every statistic 0) makes no block: without the measurement, a fade to black goes '
     'out as repeated metadata'),
    # ------------------------------------------------------------------ pass 2 of the source transport (rows_test.c)
    ('rows-odd-rounding', D + 'dvbridge_source.c',
     [('    "    a1 = (a1 + (1 << (chroma_shift - 1))) >> chroma_shift;\\n"',
       '    "    a1 = (a1 + (1 << (chroma_shift - 2))) >> chroma_shift;\\n"')],
     'rows', '127', 'the odd rows of 4:2:2 rounded otherwise than the integer filter of dvbridge_source.h'),
    # ------------------------------------------------------------------ what is drawn over the bars (cover_test_direct.c)
    ('cover-no-edges', D + 'dvbridge_source.c',
     [('            *edges |= (p->cover_read[t + i] >= 128 ? 1u : 0u) << i;',
       '            *edges |= 0u * (unsigned)p->cover_read[t + i] * (unsigned)i;')],
     'cover', '3', 'the measurement of what is drawn over the bars sees nothing: the level 5 block keeps the bars '
     'that the GUI covers'),
    # ------------------------------------------------------------------ the pack (pack_state_test.c)
    ('pack-no-restore', D + 'dvbridge_gl_pack.c',
     [('        glActiveTexture(GL_TEXTURE0);\n    }\n    glDrawArrays(GL_TRIANGLES, 0, 3);\n'
       '    ok = glGetError() == GL_NO_ERROR;\nrestore:\n    dvbridge_gl_state_restore(&state);\n',
       '        glActiveTexture(GL_TEXTURE0);\n    }\n    glDrawArrays(GL_TRIANGLES, 0, 3);\n'
       '    ok = glGetError() == GL_NO_ERROR;\nrestore:\n')],
     'pack', '7', 'the pack leaves its own GL state to the caller'),
    ('pack-no-packets', D + 'dvbridge_gl_pack.c',
     [('    glUniform1ui(program->count, count);\n', '    glUniform1ui(program->count, 0);\n')],
     'packbytes', '-', 'the metadata packets are not written into the transport'),
]
