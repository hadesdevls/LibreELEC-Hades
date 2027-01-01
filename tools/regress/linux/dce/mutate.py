#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
# Copyright (C) 2026 LibreELEC Hades
#
# The host test of the Dolby Vision tunnel on DCE: applies one mutation to a copy of the staged tree with every
# patch; the stage dcetunnel of run-linux.sh then builds it and runs the test, which must fail. Each mutation undoes or bends one
# thing the patches do (or does it where it must not), by an exact replacement of its text.
# Usage: mutate.py <staged tree> <mutation> | mutate.py --list
import os
import sys
import tempfile

DC = 'drivers/gpu/drm/amd/display/dc/'
DM = 'drivers/gpu/drm/amd/display/amdgpu_dm/'

M = {
    # display core: the tunnel
    'lb-30': (DC + 'core/dc_resource.c',
              '''	else if (pipe_ctx->stream->byte_tunnel)
		/*''', '''	else if (0)
		/*'''),
    'ipp-no-incsc': (DC + 'dce/dce_ipp.c',
                     '''	REG_UPDATE(INPUT_CSC_CONTROL, INPUT_CSC_GRPH_MODE, 0);
	ipp->byte_passthrough = true;''', '''	ipp->byte_passthrough = true;'''),
    # x86/linux-9280: the prescale at unity
    'ipp-no-prescale': (DC + 'dce/dce_ipp.c', '''		dce_ipp_program_prescale(ipp, &prescale);
''', '''		;
'''),
    # (the double bypass of LibreELEC Hades 1.0 to 1.3.2, for the prescale paths and for the LUT path)
    'ipp-prescale-bypass': (DC + 'dce/dce_ipp.c', '''		dce_ipp_program_prescale(ipp, &prescale);
''', '''		{ REG_UPDATE(PRESCALE_GRPH_CONTROL, GRPH_PRESCALE_BYPASS, 1);
		REG_UPDATE(INPUT_GAMMA_CONTROL, GRPH_INPUT_GAMMA_MODE, 1); }
'''),
    'ipp-lut-double-bypass': (DC + 'dce/dce_ipp.c', '''	REG_UPDATE(PRESCALE_GRPH_CONTROL, GRPH_PRESCALE_BYPASS, 1);
	REG_UPDATE(INPUT_GAMMA_CONTROL, GRPH_INPUT_GAMMA_MODE, 0);
}

/*
 * Hades: the graphics input path''', '''	REG_UPDATE(PRESCALE_GRPH_CONTROL, GRPH_PRESCALE_BYPASS, 1);
	REG_UPDATE(INPUT_GAMMA_CONTROL, GRPH_INPUT_GAMMA_MODE, 1);
}

/*
 * Hades: the graphics input path'''),
    'ipp-prescale-2020': (DC + 'dce/dce_ipp.c', '''		.scale = input == DC_BYTE_TUNNEL_INPUT_PRESCALE_8BIT ? 0x2020 : 0x2000,''',
                          '''		.scale = 0x2020,'''),
    'ipp-prescale-8bit-unity': (DC + 'dce/dce_ipp.c', '''		.scale = input == DC_BYTE_TUNNEL_INPUT_PRESCALE_8BIT ? 0x2020 : 0x2000,''',
                                '''		.scale = 0x2000,'''),
    'ipp-prescale-bias': (DC + 'dce/dce_ipp.c', '''		.bias = 0,
	};''', '''		.bias = 1,
	};'''),
    'ipp-no-lut-bypass': (DC + 'dce/dce_ipp.c', '''		dce_ipp_program_prescale(ipp, &prescale);
''', '''		{ dce_ipp_program_prescale(ipp, &prescale);
		REG_UPDATE(INPUT_GAMMA_CONTROL, GRPH_INPUT_GAMMA_MODE, 0); }
'''),
    # x86/linux-9281: the LUT path
    'ipp-lut-257': (DC + 'dce/dce_ipp.c', '''			REG_SET(DC_LUT_SEQ_COLOR, 0, DC_LUT_SEQ_COLOR, i << 8);''',
                    '''			REG_SET(DC_LUT_SEQ_COLOR, 0, DC_LUT_SEQ_COLOR, i * 257);'''),
    'ipp-lut-255': (DC + 'dce/dce_ipp.c', '''	for (i = 0; i < 256; i++)
		for (c = 0; c < 3; c++)''', '''	for (i = 0; i < 255; i++)
		for (c = 0; c < 3; c++)'''),
    'ipp-lut-format': (DC + 'dce/dce_ipp.c', '''	REG_SET_3(DC_LUT_CONTROL, 0,
		DC_LUT_DATA_R_FORMAT, 3,
		DC_LUT_DATA_G_FORMAT, 3,
		DC_LUT_DATA_B_FORMAT, 3);
	REG_SET(DC_LUT_RW_INDEX, 0,
		DC_LUT_RW_INDEX, 0);
	for (i = 0; i < 256; i++)''', '''	REG_SET_3(DC_LUT_CONTROL, 0,
		DC_LUT_DATA_R_FORMAT, 0,
		DC_LUT_DATA_G_FORMAT, 0,
		DC_LUT_DATA_B_FORMAT, 0);
	REG_SET(DC_LUT_RW_INDEX, 0,
		DC_LUT_RW_INDEX, 0);
	for (i = 0; i < 256; i++)'''),
    'ipp-lut-prescale-on': (DC + 'dce/dce_ipp.c', '''	REG_UPDATE(PRESCALE_GRPH_CONTROL, GRPH_PRESCALE_BYPASS, 1);
	REG_UPDATE(INPUT_GAMMA_CONTROL, GRPH_INPUT_GAMMA_MODE, 0);
}

/*
 * Hades: the graphics input path''', '''	REG_UPDATE(INPUT_GAMMA_CONTROL, GRPH_INPUT_GAMMA_MODE, 0);
}

/*
 * Hades: the graphics input path'''),
    # No 'ipp-lut-mem-on' (leaving DCP_LUT_MEM_PWR_DIS at 1 after the identity LUT is written): it is
    # an equivalent mutant. dce110_set_output_transfer_func() runs after the input path on every
    # commit and calls opp_power_on_regamma_lut(xfm, true) and then (xfm, false), and
    # dce110_opp_power_on_regamma_lut() writes DCP_LUT_MEM_PWR_DIS together with
    # DCP_REGAMMA_MEM_PWR_DIS, so the bit ends at 0 whether the input path clears it or not.
    'ipp-any-input': (DC + 'dce/dce_ipp.c', '''	if (input != DC_BYTE_TUNNEL_INPUT_PRESCALE_UNITY &&
	    input != DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY &&
	    input != DC_BYTE_TUNNEL_INPUT_PRESCALE_8BIT)
		return false;
''', ''),
    'ipp-input-not-kept': (DC + 'dce/dce_ipp.c', '''	ipp->byte_passthrough = true;
	ipp->byte_passthrough_input = input;''', '''	ipp->byte_passthrough = true;'''),
    'ipp-readback-input': (DC + 'dce/dce_ipp.c', '''	readback->input = ipp->byte_passthrough ? ipp->byte_passthrough_input :
						  DC_BYTE_TUNNEL_INPUT_NONE;''', '''	readback->input = ipp->byte_passthrough_input;'''),
    'ipp-readback-no-select': (DC + 'dce/dce_ipp.c', '''		readback->prescale_select_read = true;''', ''),
    'hwseq-input-unity': (DC + 'hwss/dce110/dce110_hwseq.c',
                          '''ipp->funcs->ipp_set_byte_passthrough(ipp, true, params->stream->byte_tunnel_input)''',
                          '''ipp->funcs->ipp_set_byte_passthrough(ipp, true, DC_BYTE_TUNNEL_INPUT_PRESCALE_UNITY)'''),
    'dc-no-input-asked': (DC + 'core/dc.c', '''	readback->input_asked = stream->byte_tunnel_input;
''', ''),
    'mask-no-select-112': (DC + 'dce/dce_ipp.h', '''	IPP_SF(PRESCALE_GRPH_CONTROL, GRPH_PRESCALE_SELECT, mask_sh), \\
''', ''),
    'mask-no-select-120': (DC + 'dce/dce_ipp.h', '''	IPP_SF(DCP0_PRESCALE_GRPH_CONTROL, GRPH_PRESCALE_SELECT, mask_sh), \\
''', ''),
    'dm-no-input-match': (DM + 'amdgpu_dm_connector.c', '''	if (rb->input != rb->input_asked || rb->input >= DC_BYTE_TUNNEL_INPUT_NONE)''',
                          '''	if (rb->input >= DC_BYTE_TUNNEL_INPUT_NONE)'''),
    'dm-no-select': (DM + 'amdgpu_dm_connector.c', '''	if (rb->prescale_select_read && (rb->prescale_select || rb->prescale_sign))''',
                     '''	if (0)'''),
    'dm-lut-as-prescale': (DM + 'amdgpu_dm_connector.c', '''	if (rb->input == DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY) {''', '''	if (0) {'''),
    'dm-lut-no-format': (DM + 'amdgpu_dm_connector.c', '''			if (rb->lut_format[i] != 3)''', '''			if (0)'''),
    'dm-lut-no-mode': (DM + 'amdgpu_dm_connector.c', '''		if (rb->input_gamma_mode)
			len += scnprintf(buf + len, size - len, "%sinput gamma LUT in mode %u, not on",''',
                       '''		if (0)
			len += scnprintf(buf + len, size - len, "%sinput gamma LUT in mode %u, not on",'''),
    'dm-8bit-as-unity': (DM + 'amdgpu_dm_connector.c',
                         '''		const u32 scale = rb->input == DC_BYTE_TUNNEL_INPUT_PRESCALE_8BIT ? 0x2020 : 0x2000;''',
                         '''		const u32 scale = 0x2000;'''),
    'dm-pipe-no-input': (DM + 'amdgpu_dm_connector.c', '''	if (stream->byte_tunnel_input >= DC_BYTE_TUNNEL_INPUT_NONE)''',
                         '''	if (stream->byte_tunnel_input > DC_BYTE_TUNNEL_INPUT_NONE)'''),
    'ipp-readback-no-green': (DC + 'dce/dce_ipp.c',
                              '''	REG_GET_2(PRESCALE_VALUES_GRPH_G, GRPH_PRESCALE_SCALE_G, &readback->prescale_scale[1],
		  GRPH_PRESCALE_BIAS_G, &readback->prescale_bias[1]);
''', ''),
    'dm-prescale-bypass': (DM + 'amdgpu_dm_connector.c', '''		if (rb->prescale_bypass)
''', '''		if (0)
'''),
    'dm-prescale-scale': (DM + 'amdgpu_dm_connector.c',
                          '''			if (rb->prescale_scale[i] != scale || rb->prescale_bias[i])''',
                          '''			if (rb->prescale_bias[i])'''),
    'dm-prescale-bias': (DM + 'amdgpu_dm_connector.c',
                         '''			if (rb->prescale_scale[i] != scale || rb->prescale_bias[i])''',
                         '''			if (rb->prescale_scale[i] != scale)'''),
    'ipp-no-restore': (DC + 'dce/dce_ipp.c',
                       '''		if (ipp_dce->input_csc_held)
			REG_UPDATE(INPUT_CSC_CONTROL,
				   INPUT_CSC_GRPH_MODE, ipp_dce->input_csc_before);''', ''),
    'ipp-resave': (DC + 'dce/dce_ipp.c',
                   '''	if (!ipp_dce->input_csc_held) {
		REG_GET(INPUT_CSC_CONTROL, INPUT_CSC_GRPH_MODE, &ipp_dce->input_csc_before);''',
                   '''	if (1) {
		REG_GET(INPUT_CSC_CONTROL, INPUT_CSC_GRPH_MODE, &ipp_dce->input_csc_before);'''),
    'ocsc-identity': (DC + 'hwss/dce110/dce110_hwseq.c',
                      '''	default_adjust.force_hw_default = pipe_ctx->stream->byte_tunnel;''',
                      '''	default_adjust.force_hw_default = false;'''),
    'no-moves': (DC + 'hwss/dce110/dce110_hwseq.c',
                 '''	bool tunnel_moves = pipe_ctx->plane_res.ipp &&
			    (pipe_ctx->stream->byte_tunnel || pipe_ctx->plane_res.ipp->byte_passthrough);''',
                 '''	bool tunnel_moves = false;'''),
    'moves-on-change-only': (DC + 'hwss/dce110/dce110_hwseq.c',
                             '''			    (pipe_ctx->stream->byte_tunnel || pipe_ctx->plane_res.ipp->byte_passthrough);''',
                             '''			    pipe_ctx->stream->byte_tunnel != pipe_ctx->plane_res.ipp->byte_passthrough;'''),
    'no-passthrough-call': (DC + 'hwss/dce110/dce110_hwseq.c',
                            '''	if (!(params->stream && params->stream->byte_tunnel && ipp->funcs->ipp_set_byte_passthrough &&''',
                            '''	if (!(params->stream && 0 && ipp->funcs->ipp_set_byte_passthrough &&'''),
    'reg-112': (DC + 'resource/dce112/dce112_resource.c',
                '''		IPP_DCE112_REG_LIST_DCE_BASE(id)\\''', '''		IPP_DCE110_REG_LIST_DCE_BASE(id)\\'''),
    'reg-120': (DC + 'resource/dce120/dce120_resource.c',
                '''		IPP_DCE120_MASK_SH_LIST_SOC(_MASK)''', '''		IPP_DCE120_MASK_SH_LIST_SOC_BASE(_MASK)'''),
    'readback-no-incsc': (DC + 'dce/dce_ipp.c',
                          '''		REG_GET(INPUT_CSC_CONTROL, INPUT_CSC_GRPH_MODE, &readback->input_csc_mode);''', ''),
    'readback-lb': (DC + 'dce/dce_transform.c',
                    '''	REG_GET_2(LB_DATA_FORMAT,
		  PIXEL_DEPTH, &readback->lb_pixel_depth,
		  PIXEL_EXPAN_MODE, &readback->lb_expan_mode);''', ''),
    # display core: ordinary output
    'normal-ocsc': (DC + 'hwss/dce110/dce110_hwseq.c',
                    '''	default_adjust.force_hw_default = pipe_ctx->stream->byte_tunnel;''',
                    '''	default_adjust.force_hw_default = true;'''),
    'normal-lb': (DC + 'core/dc_resource.c',
                  '''	else if (pipe_ctx->stream->byte_tunnel)
		/*''', '''	else if (1)
		/*'''),
    'normal-ipp': (DC + 'hwss/dce110/dce110_hwseq.c',
                   '''	if (!(params->stream && params->stream->byte_tunnel && ipp->funcs->ipp_set_byte_passthrough &&''',
                   '''	if (!(params->stream && 1 && ipp->funcs->ipp_set_byte_passthrough &&'''),
    'normal-moves': (DC + 'hwss/dce110/dce110_hwseq.c',
                     '''	if (pipe_ctx->plane_state->update_bits.full_update || tunnel_moves)''',
                     '''	if (1)'''),
    # amdgpu_dm: the check of the validated pipe and the verdict on the read back
    'dm-lb': (DM + 'amdgpu_dm_connector.c',
              '''	if (scl->lb_params.depth != LB_PIXEL_DEPTH_24BPP)''', '''	if (0)'''),
    'dm-taps': (DM + 'amdgpu_dm_connector.c',
                '''	if (scl->taps.h_taps != 1 || scl->taps.v_taps != 1 ||''',
                '''	if (scl->taps.h_taps != 1 ||'''),
    'dm-ratio': (DM + 'amdgpu_dm_connector.c',
                 '''	    scl->ratios.horz.value != dc_fixpt_one.value ||''', ''),
    'dm-viewport': (DM + 'amdgpu_dm_connector.c',
                    '''	if (scl->viewport.x || scl->viewport.y || scl->viewport.width != w ||''',
                    '''	if (scl->viewport.y || scl->viewport.width != w ||'''),
    'dm-dither': (DM + 'amdgpu_dm_connector.c',
                  '''	    bd->flags.SPATIAL_DITHER_ENABLED || bd->flags.FRAME_MODULATION_ENABLED)''',
                  '''	    bd->flags.FRAME_MODULATION_ENABLED)''', 1),
    'dm-clamp': (DM + 'amdgpu_dm_connector.c',
                 '''	if (stream->clamping.clamping_level != CLAMPING_FULL_RANGE ||''', '''	if (0 ||''', 1),
    'dm-pipes': (DM + 'amdgpu_dm_connector.c',
                 '''	if (pipes != 1 || !pipe || !pipe->plane_state || pipe->bottom_pipe || pipe->next_odm_pipe) {''',
                 '''	if (!pipe || !pipe->plane_state || pipe->next_odm_pipe) {'''),
    'dm-capable': (DM + 'amdgpu_dm_connector.c',
                   '''	if (!pipe->plane_res.ipp || !pipe->plane_res.ipp->byte_passthrough_capable ||''',
                   '''	if (!pipe->plane_res.ipp ||'''),
    'dm-flag': (DM + 'amdgpu_dm_connector.c',
                '''	if (!stream->byte_tunnel)
		len += scnprintf(buf + len, size - len, "the stream is not a byte tunnel for DC");''', '', 1),
    'rb-incsc': (DM + 'amdgpu_dm_connector.c',
                 '''	if (rb->input_csc_mode)
		len +=''', '''	if (0)
		len +='''),
    'rb-lb': (DM + 'amdgpu_dm_connector.c',
              '''	if (rb->lb_pixel_depth != 1)''', '''	if (0)'''),
    'rb-ocsc': (DM + 'amdgpu_dm_connector.c',
                '''	if (rb->output_csc_mode)''', '''	if (0)'''),
    # linux-9888 (issue 20): the blender of the tunnel
    'blnd-no-feedthrough': (DC + 'hwss/dce/dce_hwseq.c',
                            '''	REG_UPDATE(BLND_CONTROL[blnd_inst], BLND_FEEDTHROUGH_EN, 1);
''', ''),
    'blnd-no-superaa': (DC + 'hwss/dce/dce_hwseq.c',
                        '''	REG_UPDATE_2(BLND_CONTROL2[blnd_inst],
		BLND_SUPERAA_DEGAMMA_EN, 0,
		BLND_SUPERAA_REGAMMA_EN, 0);''', ''),
    'blnd-no-degamma': (DC + 'hwss/dce/dce_hwseq.c',
                        '''		BLND_SUPERAA_DEGAMMA_EN, 0,
		BLND_SUPERAA_REGAMMA_EN, 0);''', '''		BLND_SUPERAA_DEGAMMA_EN, 1,
		BLND_SUPERAA_REGAMMA_EN, 0);'''),
    'blnd-no-restore': (DC + 'hwss/dce/dce_hwseq.c',
                        '''		if (hws->blnd_tunnel_held[blnd_inst])
			REG_WRITE(BLND_CONTROL2[blnd_inst], hws->blnd_control2_before[blnd_inst]);''', ''),
    'blnd-resave': (DC + 'hwss/dce/dce_hwseq.c',
                    '''	if (!hws->blnd_tunnel_held[blnd_inst]) {
		hws->blnd_control2_before[blnd_inst] = REG_READ(BLND_CONTROL2[blnd_inst]);''',
                    '''	if (1) {
		hws->blnd_control2_before[blnd_inst] = REG_READ(BLND_CONTROL2[blnd_inst]);'''),
    'blnd-no-call': (DC + 'hwss/dce110/dce110_hwseq.c',
                     '''				    pipe_ctx->stream->byte_tunnel &&
				    blender_mode == BLND_MODE_CURRENT_PIPE);''',
                     '''				    0 &&
				    blender_mode == BLND_MODE_CURRENT_PIPE);'''),
    'blnd-normal': (DC + 'hwss/dce110/dce110_hwseq.c',
                    '''				    pipe_ctx->stream->byte_tunnel &&
				    blender_mode == BLND_MODE_CURRENT_PIPE);''',
                    '''				    1 &&
				    blender_mode == BLND_MODE_CURRENT_PIPE);'''),
    'blnd-reg-112': (DC + 'hwss/dce/dce_hwseq.h',
                     '''	HWSEQ_PHYPLL_REG_LIST(CRTC), \\
	HWSEQ_BLND_TUNNEL_REG_LIST()''', '''	HWSEQ_PHYPLL_REG_LIST(CRTC)'''),
    'blnd-mask-120': (DC + 'hwss/dce/dce_hwseq.h',
                      '''	HWSEQ_BLND_TUNNEL_MASK_SH_LIST(mask_sh, BLND0_BLND_),\\
''', ''),
    'blnd-readback-held': (DC + 'hwss/dce/dce_hwseq.c',
                           '''	readback->blnd_read = hws->blnd_tunnel_held[blnd_inst];''',
                           '''	readback->blnd_read = true;'''),
    # linux-9888: the line buffer's keyer
    'keyer-no-clear': (DC + 'dce/dce_transform.c',
                       '''	REG_UPDATE_2(LB_KEYER_COLOR_CTRL,
		     LB_KEYER_COLOR_EN, 0,
		     LB_KEYER_COLOR_REP_EN, 0);''', ''),
    'keyer-no-rep': (DC + 'dce/dce_transform.c',
                     '''		     LB_KEYER_COLOR_EN, 0,
		     LB_KEYER_COLOR_REP_EN, 0);''', '''		     LB_KEYER_COLOR_EN, 0,
		     LB_KEYER_COLOR_REP_EN, 1);'''),
    'keyer-no-restore': (DC + 'dce/dce_transform.c',
                         '''		REG_WRITE(LB_KEYER_COLOR_CTRL, xfm_dce->lb_keyer_before);
''', ''),
    'keyer-resave': (DC + 'dce/dce_transform.c',
                     '''	if (!xfm_dce->lb_keyer_held) {
		xfm_dce->lb_keyer_before = REG_READ(LB_KEYER_COLOR_CTRL);''',
                     '''	if (1) {
		xfm_dce->lb_keyer_before = REG_READ(LB_KEYER_COLOR_CTRL);'''),
    'keyer-no-call': (DC + 'hwss/dce110/dce110_hwseq.c',
                      '''									  pipe_ctx->stream->byte_tunnel);''',
                      '''									  false);'''),
    'keyer-normal': (DC + 'hwss/dce110/dce110_hwseq.c',
                     '''									  pipe_ctx->stream->byte_tunnel);''',
                     '''									  true);'''),
    'keyer-reg-120': (DC + 'resource/dce120/dce120_resource.c',
                      '''		XFM_DCE112_TUNNEL_REG_LIST(id) /* Hades */\\''', '''\\'''),
    # linux-9888: the read back of the other stages, and the verdict on it
    'rb-mi': (DC + 'dce/dce_mem_input.c', '''	readback->mi_read = true;''', ''),
    'rb-enc-call': (DC + 'core/dc.c', '''	if (pipe->stream_res.stream_enc &&
	    pipe->stream_res.stream_enc->funcs->se_read_byte_tunnel_dce)''', '''	if (0 &&
	    pipe->stream_res.stream_enc->funcs->se_read_byte_tunnel_dce)'''),
    'rb-fmt-extra': (DC + 'dce/dce_opp.c', '''		readback->fmt_extra_read = true;''', ''),
    'st-answered': (DM + 'amdgpu_dm_connector.c',
                    '''	if (!rb->mi_read || !rb->cursor_read || !rb->dcp_extra_read || !rb->lb_keyer_read ||''',
                    '''	if (0 || !rb->cursor_read || !rb->dcp_extra_read || !rb->lb_keyer_read ||'''),
    'st-enc-answered': (DM + 'amdgpu_dm_connector.c',
                        '''	    !rb->scl_extra_read || !rb->blnd_read || !rb->fmt_extra_read || !rb->enc_read)''',
                        '''	    !rb->scl_extra_read || !rb->blnd_read || !rb->fmt_extra_read)'''),
    'st-cursor': (DM + 'amdgpu_dm_connector.c', '''	if (rb->cursor_read && rb->cursor_en)''', '''	if (0)'''),
    'st-keyer': (DM + 'amdgpu_dm_connector.c', '''	if (rb->lb_keyer_read && rb->lb_keyer != rb->lb_keyer_set)''',
                 '''	if (0)'''),
    'st-blnd': (DM + 'amdgpu_dm_connector.c', '''	if (rb->blnd_read && rb->blnd_control != rb->blnd_control_set)''',
                '''	if (0)'''),
    'st-blnd2': (DM + 'amdgpu_dm_connector.c', '''	if (rb->blnd_read && rb->blnd_control2 != rb->blnd_control2_set)''',
                 '''	if (0)'''),
    'st-fmt': (DM + 'amdgpu_dm_connector.c',
               '''	if (rb->fmt_extra_read && (rb->fmt_subsampling_mode || rb->fmt_cbcr_bypass))''',
               '''	if (rb->fmt_extra_read && (rb->fmt_subsampling_mode))'''),
    'st-enc': (DM + 'amdgpu_dm_connector.c',
               '''	if (rb->enc_read && (rb->enc_deep_color_en || rb->enc_deep_color_depth ||''',
               '''	if (rb->enc_read && (rb->enc_deep_color_en ||'''),
    'st-enc-pixel': (DM + 'amdgpu_dm_connector.c', '''			     rb->enc_pixel_encoding || rb->enc_color_format))''',
                     '''			     rb->enc_color_format))'''),
    'st-avmute': (DM + 'amdgpu_dm_connector.c', '''	if (rb->enc_read && rb->enc_avmute)''', '''	if (0)'''),
    'st-surface': (DM + 'amdgpu_dm_connector.c',
                   '''	if (rb->mi_read && (rb->grph_depth != 2 || rb->grph_format || rb->grph_expansion != 1 ||''',
                   '''	if (rb->mi_read && (rb->grph_depth != 2 || rb->grph_format ||'''),
    # linux-9905: which display cores offer the tunnel, and what a choice does
    'offer-vega-m-asked': (DM + 'amdgpu_dm_connector.c', '''	case DCE_VERSION_11_22:
	case DCE_VERSION_12_0:
	case DCE_VERSION_12_1:
		return true;
	default:
		return false;''', '''	case DCE_VERSION_12_0:
	case DCE_VERSION_12_1:
		return true;
	default:
		return false;'''),
    'offer-vega-asked': (DM + 'amdgpu_dm_connector.c', '''	case DCE_VERSION_12_0:
	case DCE_VERSION_12_1:
		return true;
	default:
		return false;''', '''		return true;
	default:
		return false;'''),
    'offer-polaris-asked': (DM + 'amdgpu_dm_connector.c', '''	case DCE_VERSION_11_2:
	case DCE_VERSION_11_22:
	case DCE_VERSION_12_0:
	case DCE_VERSION_12_1:
		return true;''', '''	case DCE_VERSION_11_22:
	case DCE_VERSION_12_0:
	case DCE_VERSION_12_1:
		return true;'''),
    'offer-off-lost': (DM + 'amdgpu_dm_connector.c', '''	case AMDGPU_DVBRIDGE_DCE_OFF:
		return false;
''', ""),
    # (no mutant of the case of 1 alone, nor of what the parameter reads: since every reviewed core offers the tunnel
    # by itself, both give what the case of 0 gives; a core that does not would bring them back)
    'offer-zero-is-off': (DM + 'amdgpu_dm_connector.c', '''	if (val && sysfs_streq(val, "0")) {''', '''	if (0) {'''),
    'offer-reads-choice': (DM + 'amdgpu_dm_connector.c', '''			 READ_ONCE(amdgpu_dm_dvbridge_dce_found));''',
                           '''			 false);'''),
    # linux-9889: the CRC of the tunnel
    'crc-get-crtc': (DC + 'core/dc.c', '''	if (idx == 0 && stream->byte_tunnel && stream->byte_tunnel_crc_fmt &&''',
                     '''	if (0 && stream->byte_tunnel && stream->byte_tunnel_crc_fmt &&'''),
    'crc-get-param': (DC + 'core/dc.c', '''	if (idx == 0 && stream->byte_tunnel && stream->byte_tunnel_crc_fmt &&''',
                      '''	if (idx == 0 && stream->byte_tunnel &&'''),
    'crc-no-config': (DC + 'core/dc.c', '''			enable && pipe->stream->byte_tunnel && pipe->stream->byte_tunnel_crc_fmt);''',
                      '''			false);'''),
    'crc-normal': (DC + 'core/dc.c', '''			enable && pipe->stream->byte_tunnel && pipe->stream->byte_tunnel_crc_fmt);''',
                   '''			enable);'''),
    'crc-no-mask': (DC + 'dce/dce_opp.c', '''	REG_UPDATE(FMT_CRC_SIG_BLUE_CONTROL_MASK, FMT_CRC_SIG_BLUE_MASK, 0xffff);''', ''),
    'crc-no-cont': (DC + 'dce/dce_opp.c', '''	REG_UPDATE_2(FMT_CRC_CNTL, FMT_CRC_CONT_EN, 1, FMT_CRC_EN, 1);''',
                    '''	REG_UPDATE(FMT_CRC_CNTL, FMT_CRC_EN, 1);'''),
    'crc-no-off': (DC + 'dce/dce_opp.c', '''			REG_UPDATE_2(FMT_CRC_CNTL, FMT_CRC_EN, 0, FMT_CRC_CONT_EN, 0);''', ''),
    'crc-touch-off': (DC + 'dce/dce_opp.c', '''		if (opp110->fmt_crc_on)
			REG_UPDATE_2(FMT_CRC_CNTL, FMT_CRC_EN, 0, FMT_CRC_CONT_EN, 0);''',
                      '''		REG_UPDATE_2(FMT_CRC_CNTL, FMT_CRC_EN, 0, FMT_CRC_CONT_EN, 0);'''),
    'crc-swap': (DC + 'dce/dce_opp.c', '''	REG_GET_2(FMT_CRC_SIG_RED_GREEN, FMT_CRC_SIG_RED, r_cr, FMT_CRC_SIG_GREEN, g_y);''',
                 '''	REG_GET_2(FMT_CRC_SIG_RED_GREEN, FMT_CRC_SIG_RED, g_y, FMT_CRC_SIG_GREEN, r_cr);'''),
    # linux-9906: the dynamic expansion of a pipe that DC kept
    'kept-no-call': (DC + 'hwss/dce110/dce110_hwseq.c', '''	if (pipe_ctx->stream_res.opp->byte_tunnel_no_expansion !=
	    dce110_stream_no_dyn_expansion(pipe_ctx->stream))''', '''	if (0)'''),
    'kept-way-in-only': (DC + 'hwss/dce110/dce110_hwseq.c', '''	if (pipe_ctx->stream_res.opp->byte_tunnel_no_expansion !=
	    dce110_stream_no_dyn_expansion(pipe_ctx->stream))''',
                         '''	if (!pipe_ctx->stream_res.opp->byte_tunnel_no_expansion &&
	    dce110_stream_no_dyn_expansion(pipe_ctx->stream))'''),
    'kept-every-frame': (DC + 'hwss/dce110/dce110_hwseq.c', '''	if (pipe_ctx->stream_res.opp->byte_tunnel_no_expansion !=
	    dce110_stream_no_dyn_expansion(pipe_ctx->stream))''', '''	if (pipe_ctx->stream->byte_tunnel)'''),
    'kept-normal': (DC + 'hwss/dce110/dce110_hwseq.c', '''	if (pipe_ctx->stream_res.opp->byte_tunnel_no_expansion !=
	    dce110_stream_no_dyn_expansion(pipe_ctx->stream))''', '''	if (1)'''),
    # linux-9907: what follows a bad read back
    'verdict-for-good': (DM + 'amdgpu_dm_connector.c', '''	if (kept && dm->dvbridge_readback <= DVBRIDGE_READBACK_KEPT_BAD) {''', '''	if (0) {'''),
    'verdict-never-for-good': (DM + 'amdgpu_dm_connector.c', '''	if (kept && dm->dvbridge_readback <= DVBRIDGE_READBACK_KEPT_BAD) {''',
                               '''	if (kept) {'''),
    'verdict-frames-go-on': (DM + 'amdgpu_dm_connector.c', '''		return !goes_on;''', '''		return false;'''),
    'verdict-not-whole': (DM + 'amdgpu_dm_connector.c', '''		stream->link->link_state_valid = false;''', ''),
    'verdict-whole-once': (DM + 'amdgpu_dm_connector.c', '''	if (dm->dvbridge_readback != DVBRIDGE_READBACK_KEPT_BAD &&
	    dm->dvbridge_readback != DVBRIDGE_READBACK_WHOLE)''', '''	if (dm->dvbridge_readback != DVBRIDGE_READBACK_KEPT_BAD)'''),
    'crc-reg-112': (DC + 'resource/dce112/dce112_resource.c', '''	OPP_DCE_112_TUNNEL_REG_LIST(id) /* Hades */\\''', '''\\'''),
}

if sys.argv[1] == '--list':
    print(' '.join(M))
    sys.exit(0)
S, name = sys.argv[1:3]
path, old, new = M[name][:3]
nth = M[name][3] if len(M[name]) > 3 else 0


def write_change(value):
    # One private inode per edit, even when the input is linked to the
    # complete tree. Never truncate the reference or another variant.
    target = os.path.join(S, path)
    with tempfile.NamedTemporaryFile('w', encoding='utf-8', dir=os.path.dirname(target), delete=False) as f:
        f.write(value)
    os.replace(f.name, target)


with open(S + '/' + path, encoding='utf-8') as f:
    text = f.read()
n = text.count(old)
if nth and n >= nth:
    i = -1
    for _ in range(nth):
        i = text.index(old, i + 1)
    text = text[:i] + new + text[i + len(old):]
    write_change(text)
    print('mutation %s applied to %s (occurrence %d of %d)' % (name, path, nth, n))
    sys.exit(0)
if n != 1:
    sys.exit('mutation %s: the text occurs %d times in %s' % (name, n, path))
write_change(text.replace(old, new))
print('mutation %s applied to %s' % (name, path))
