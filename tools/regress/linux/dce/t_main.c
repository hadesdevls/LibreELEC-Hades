// SPDX-License-Identifier: MIT
/*
 * Hades: host test of the Dolby Vision byte tunnel on DCE 11.2 (Polaris, Vega M) and DCE 12 (Vega 10,
 * 12, 20): linux-9969 (display core) and linux-9970 (amdgpu_dm), and for issue 20 of LibreELEC Hades,
 * linux-9888 (the blender fed through, its SuperAA curves and the line buffer's keyer off for the
 * tunnel, and the read back of every stage up to the HDMI encoder) and linux-9889 (the CRC of the
 * tunnel taken by the formatter), and linux-9280 and linux-9281 (the graphics input path: the prescale at
 * unity, the legacy input gamma LUT as the identity, or the prescale of an 8-bit surface, as
 * amdgpu.dvbridge_dce_input asks). For issue 79, linux-9906 (the dynamic expansion of the formatter where the
 * tunnel takes over the timing of the stream before it, whose pipe DC keeps) and linux-9907 (what a bad read
 * back of such a pipe refuses, and until when).
 *
 * The display core's own files are built here, unchanged (dce_ipp.c, dce_transform.c, dce_opp.c,
 * dce_mem_input.c, dce_stream_encoder.c, dce110_hwseq.c, dce112/dce120_hwseq.c, dc_resource.c,
 * dc_hw_sequencer.c, dc_helper.c...), with the blocks of a pipe made by the pools' own create
 * functions (dce112_resource.c, dce120_resource.c: their register lists), over a fake register file
 * (fakereg.c). A pipe is programmed as DCE programs it for a plane and a stream:
 *
 *   resource_build_scaling_params(), resource_build_bit_depth_reduction_params(),
 *   resource_build_info_frame() (the validation side), then dce110_program_front_end_for_pipe() (what
 *   apply_ctx_for_surface() does for each pipe), the formatter as
 *   dce110_apply_single_controller_ctx_to_hw() programs it, and the HDMI InfoFrames of the stream
 *   encoder (update_hdmi_info_packets()).
 *
 * Built against the display core of the recipe with every patch but linux-9281 ("base") and with it
 * ("new"), by the stage dcetunnel of tools/regress/linux/run-linux.sh:
 *
 *   t-base normal <log> / t-new normal <log>: ordinary scenarios (no tunnel), every register write in
 *     order with the DC function that made it: the two logs must be the same byte for byte;
 *   t-new tunnel: the register image of the tunnel (entry from a desktop, from a desktop that used the
 *     input gamma LUT, with and without the update bits of the plane), the exact set of registers in
 *     which it differs from the same stream without the tunnel, the way out (the image before, the
 *     graphics input CSC as the VBIOS left it), the InfoFrames in the AFMT registers, the read back,
 *     and the checks of amdgpu_dm on good and bad pipes.
 */
#include "dm_services.h"
#include "dc.h"
#include "core_types.h"
#include "resource.h"
#include "ipp.h"
#include "transform.h"
#include "opp.h"
#include "mem_input.h"
#include "stream_encoder.h"
#include "dce/dce_ipp.h"
#include "dce/dce_transform.h"
#include "dce/dce_opp.h"
#include "dce/dce_stream_encoder.h"
#include "dce/dce_mem_input.h"
#include "hwss/dce/dce_hwseq.h"

#define FAKE_REGS (1u << 18)
extern uint32_t fake_regs[FAKE_REGS];
extern FILE *fake_log;
extern unsigned long fake_writes, fake_zero_writes, fake_zero_reads, fake_out_of_range;
extern int shim_warnings;
void fake_reset(void);

/* the pools' own create functions (tu_dce112.c, tu_dce120.c) and the static front end (tu_hwseq.c) */
struct input_pixel_processor *t112_ipp(struct dc_context *ctx, uint32_t inst);
struct transform *t112_xfm(struct dc_context *ctx, uint32_t inst);
struct output_pixel_processor *t112_opp(struct dc_context *ctx, uint32_t inst);
struct mem_input *t112_mi(struct dc_context *ctx, uint32_t inst);
struct dce_hwseq *t112_hwseq(struct dc_context *ctx);
struct stream_encoder *t112_se(struct dc_context *ctx);
struct timing_generator *t112_tg(struct dc_context *ctx);
struct input_pixel_processor *t120_ipp(struct dc_context *ctx, uint32_t inst);
struct transform *t120_xfm(struct dc_context *ctx, uint32_t inst);
struct output_pixel_processor *t120_opp(struct dc_context *ctx, uint32_t inst);
struct mem_input *t120_mi(struct dc_context *ctx, uint32_t inst);
struct dce_hwseq *t120_hwseq(struct dc_context *ctx);
struct stream_encoder *t120_se(struct dc_context *ctx);
struct timing_generator *t120_tg(struct dc_context *ctx);
void t_program_front_end_for_pipe(struct dc *dc, struct pipe_ctx *pipe_ctx);
void t_program_surface_visibility(struct dc *dc, struct pipe_ctx *pipe_ctx);
void t_set_stream_dyn_expansion(struct output_pixel_processor *opp, const struct dc_stream_state *stream);
void dce112_hw_sequencer_construct(struct dc *dc);
void dce120_hw_sequencer_construct(struct dc *dc);

#ifdef HADES_NEW
bool amdgpu_dm_dvbridge_dce_pipe_why(const struct dc_state *context,
				     const struct dc_stream_state *stream, char *buf, size_t size);
bool amdgpu_dm_dvbridge_dce_readback_why(const struct dc_byte_tunnel_readback *rb, char *buf,
					 size_t size);
bool amdgpu_dm_dvbridge_dce_stages_why(const struct dc_byte_tunnel_readback *rb, char *buf,
					size_t size);
#endif

static int failures, checks;

#ifdef HADES_NEW
/* Hades (linux-9281): the input path that the tunnel's streams ask for in this run (amdgpu.dvbridge_dce_input) */
static enum dc_byte_tunnel_input t_input = DC_BYTE_TUNNEL_INPUT_PRESCALE_UNITY;
static const char *const t_input_name[] = { "prescale-unity", "lut-identity", "prescale-8bit", "none" };
extern uint32_t fake_watch_addr;
extern uint32_t fake_watch[4096];
extern unsigned int fake_watch_n;
#endif

#define CHECK(cond, ...) do { checks++; if (!(cond)) { failures++; printf("FAIL: " __VA_ARGS__); printf("\n"); } } while (0)

struct layout {
	const char *name;
	enum dce_version version;
	struct input_pixel_processor *(*ipp)(struct dc_context *ctx, uint32_t inst);
	struct transform *(*xfm)(struct dc_context *ctx, uint32_t inst);
	struct output_pixel_processor *(*opp)(struct dc_context *ctx, uint32_t inst);
	struct mem_input *(*mi)(struct dc_context *ctx, uint32_t inst);
	struct dce_hwseq *(*hwseq)(struct dc_context *ctx);
	struct stream_encoder *(*se)(struct dc_context *ctx);
	struct timing_generator *(*tg)(struct dc_context *ctx);
	void (*construct)(struct dc *dc);
};

static const struct layout layouts[] = {
	{ "DCE 11.2", DCE_VERSION_11_2, t112_ipp, t112_xfm, t112_opp, t112_mi, t112_hwseq, t112_se, t112_tg,
	  dce112_hw_sequencer_construct },
	{ "DCE 11.22", DCE_VERSION_11_22, t112_ipp, t112_xfm, t112_opp, t112_mi, t112_hwseq, t112_se, t112_tg,
	  dce112_hw_sequencer_construct },
	{ "DCE 12.0", DCE_VERSION_12_0, t120_ipp, t120_xfm, t120_opp, t120_mi, t120_hwseq, t120_se, t120_tg,
	  dce120_hw_sequencer_construct },
	{ "DCE 12.1", DCE_VERSION_12_1, t120_ipp, t120_xfm, t120_opp, t120_mi, t120_hwseq, t120_se, t120_tg,
	  dce120_hw_sequencer_construct },
};

/* one display pipe of a pool, and what DC holds around it */
struct rig {
	const struct layout *l;
	struct dc *dc;
	struct dc_context ctx;
	struct resource_pool pool;
	struct resource_funcs pool_funcs;
	struct timing_generator *tg;
	struct input_pixel_processor *ipp;
	struct transform *xfm;
	struct output_pixel_processor *opp;
	struct mem_input *mi;
	struct stream_encoder *se;
	struct pipe_ctx pipe;
	/* the link of the stream: the packet log of dc_resource.c (linux-9980) names it */
	struct dc_link *link;
};

static void rig_make(struct rig *r, const struct layout *l)
{
	memset(r, 0, sizeof(*r));
	r->l = l;
	r->dc = calloc(1, sizeof(*r->dc));
	r->dc->ctx = &r->ctx;
	r->ctx.dc = r->dc;
	r->ctx.dce_version = l->version;
	r->dc->res_pool = &r->pool;
	r->pool.funcs = &r->pool_funcs;
	r->dc->debug.visual_confirm = VISUAL_CONFIRM_DISABLE;
	r->dc->current_state = calloc(1, sizeof(*r->dc->current_state));
	r->dc->hwseq = l->hwseq(&r->ctx);
	l->construct(r->dc);
	r->ipp = l->ipp(&r->ctx, 0);
	r->xfm = l->xfm(&r->ctx, 0);
	r->opp = l->opp(&r->ctx, 0);
	r->mi = l->mi(&r->ctx, 0);
	r->se = l->se(&r->ctx);
	r->tg = l->tg(&r->ctx);
	r->link = calloc(1, sizeof(*r->link));
}

struct scen {
	const char *name;
	int w, h;			/* the raster */
	int sw, sh;			/* the plane's source, scaled to the raster */
	enum surface_pixel_format fmt;
	enum dc_dither_option dither;
	bool tunnel;
	bool lut;			/* a legacy gamma that is not the identity */
	enum dc_transfer_func_type in_type;
	enum dc_transfer_func_predefined in_tf;
	enum dc_transfer_func_type out_type;
	enum dc_transfer_func_predefined out_tf;
	enum dc_color_space out_cs;
	enum clamping_range clamp;
	bool dv_infoframes;		/* the AVI InfoFrame and Dolby VSIF of the tunnel */
};

static void checksum(struct dc_info_packet *p, int len)
{
	unsigned int s = p->hb0 + p->hb1 + p->hb2;
	int i;

	for (i = 1; i <= len; i++)
		s += p->sb[i];
	p->sb[0] = (uint8_t)(0x100 - (s & 0xff));
}

/* the AVI InfoFrame of the tunnel (RGB, full range, the CTA VIC), as a DC info packet */
static void dv_avi(struct dc_info_packet *p, uint8_t vic)
{
	memset(p, 0, sizeof(*p));
	p->valid = true;
	p->hb0 = 0x82;
	p->hb1 = 0x02;
	p->hb2 = 0x0d;
	p->sb[1] = 0x00;	/* RGB, no active format */
	p->sb[2] = 0x00;
	p->sb[3] = 0x08;	/* full range */
	p->sb[4] = vic;
	checksum(p, 13);
}

/* the Dolby vendor InfoFrame of the tunnel: 27 bytes, OUI 00-D0-46, Standard */
static void dv_vsif(struct dc_info_packet *p)
{
	memset(p, 0, sizeof(*p));
	p->valid = true;
	p->hb0 = 0x81;
	p->hb1 = 0x01;
	p->hb2 = 0x1b;
	p->sb[1] = 0x46;
	p->sb[2] = 0xd0;
	p->sb[3] = 0x00;
	p->sb[4] = 0x02;
	p->sb[27] = 0x5a;	/* the last byte of the payload: it must reach the wire too */
	checksum(p, 27);
}

/* A stream and a plane of the scenario on the pipe, built as DC builds them before programming. */
static void rig_build(struct rig *r, const struct scen *s, bool full_update)
{
	struct dc_stream_state *st = calloc(1, sizeof(*st));
	struct dc_plane_state *pl = calloc(1, sizeof(*pl));
	struct pipe_ctx *p = &r->pipe;
	int i;

	st->ctx = &r->ctx;
	st->link = r->link;
	st->signal = SIGNAL_TYPE_HDMI_TYPE_A;
	st->timing.h_addressable = s->w;
	st->timing.v_addressable = s->h;
	st->timing.h_total = s->w == 3840 ? 4400 : s->w == 1920 ? 2200 : 1650;
	st->timing.v_total = s->h == 2160 ? 2250 : s->h == 1080 ? 1125 : 750;
	st->timing.h_sync_width = 44;
	st->timing.v_sync_width = 5;
	st->timing.pix_clk_100hz = s->w == 3840 ? 5940000 : 1485000;
	st->timing.pixel_encoding = PIXEL_ENCODING_RGB;
	st->timing.display_color_depth = COLOR_DEPTH_888;
	st->timing.vic = s->w == 3840 ? 97 : 16;
	st->src = (struct rect){ 0, 0, s->w, s->h };
	st->dst = (struct rect){ 0, 0, s->w, s->h };
	st->output_color_space = s->out_cs;
	st->dither_option = s->dither;
	st->out_transfer_func.type = s->out_type;
	st->out_transfer_func.tf = s->out_tf;
#ifdef HADES_NEW
	st->byte_tunnel = s->tunnel;
	st->byte_tunnel_crc_fmt = s->tunnel;
	/* (as amdgpu_dm_dvbridge_fill_stream(): set on the tunnel's streams only) */
	if (s->tunnel)
		st->byte_tunnel_input = t_input;
#endif
	if (s->dv_infoframes) {
		dv_avi(&st->avi_infopacket, (uint8_t)st->timing.vic);
		dv_vsif(&st->vsp_infopacket);
	}

	pl->ctx = &r->ctx;
	pl->format = s->fmt;
	pl->src_rect = (struct rect){ 0, 0, s->sw, s->sh };
	pl->dst_rect = (struct rect){ 0, 0, s->w, s->h };
	pl->clip_rect = pl->dst_rect;
	pl->plane_size.surface_size = pl->src_rect;
	pl->plane_size.surface_pitch = s->sw;
	pl->rotation = ROTATION_ANGLE_0;
	pl->color_space = COLOR_SPACE_SRGB;
	pl->in_transfer_func.type = s->in_type;
	pl->in_transfer_func.tf = s->in_tf;
	pl->gamma_correction.is_identity = !s->lut;
	pl->gamma_correction.num_entries = s->lut ? 256 : 0;
	for (i = 0; s->lut && i < 256; i++) {
		pl->gamma_correction.entries.red[i] = dc_fixpt_from_int(255 - i);
		pl->gamma_correction.entries.green[i] = dc_fixpt_from_int(i);
		pl->gamma_correction.entries.blue[i] = dc_fixpt_from_int(i / 2);
	}
	pl->visible = true;
	if (full_update)
		pl->update_bits.full_update = 1;

	memset(p, 0, sizeof(*p));
	p->stream = st;
	p->plane_state = pl;
	p->pipe_idx = 0;
	p->plane_res.ipp = r->ipp;
	p->plane_res.xfm = r->xfm;
	p->plane_res.mi = r->mi;
	p->stream_res.opp = r->opp;
	p->stream_res.tg = r->tg;
	p->stream_res.stream_enc = r->se;

	CHECK(resource_build_scaling_params(p), "%s, %s: resource_build_scaling_params() failed",
	      r->l->name, s->name);
	resource_build_bit_depth_reduction_params(st, &st->bit_depth_params);
	st->clamping.pixel_encoding = st->timing.pixel_encoding;
	st->clamping.clamping_level = s->clamp;
	st->clamping.c_depth = st->timing.display_color_depth;
	resource_build_info_frame(p);
	/* the validated state, as dc_stream_read_byte_tunnel() and amdgpu_dm look for the pipe */
	r->dc->current_state->res_ctx.pipe_ctx[0] = *p;
}

/* What DCE programs for the pipe: the front end, the formatter, the InfoFrames. */
static void rig_program(struct rig *r)
{
	struct pipe_ctx *p = &r->pipe;
	struct dc_stream_state *st = p->stream;

	t_program_front_end_for_pipe(r->dc, p);
	/* the blender and the blank, as dce110_apply_ctx_for_surface() after the front end */
	t_program_surface_visibility(r->dc, p);
	/* as dce110_apply_single_controller_ctx_to_hw() */
	r->opp->funcs->opp_program_fmt(r->opp, &st->bit_depth_params, &st->clamping);
	r->opp->funcs->opp_set_dyn_expansion(r->opp, COLOR_SPACE_YCBCR601,
					     st->timing.display_color_depth, st->signal);
	/* as dce110_update_info_frame() */
	r->se->funcs->update_hdmi_info_packets(r->se, &p->stream_res.encoder_info_frame);
}

static const struct scen desktop_4k = {
	"desktop 2160p, sRGB degamma", 3840, 2160, 3840, 2160, SURFACE_PIXEL_FORMAT_GRPH_ARGB8888,
	DITHER_OPTION_DEFAULT, false, false, TF_TYPE_PREDEFINED, TRANSFER_FUNCTION_SRGB, TF_TYPE_BYPASS,
	TRANSFER_FUNCTION_SRGB, COLOR_SPACE_SRGB, CLAMPING_FULL_RANGE, false };
static const struct scen lut_scaled = {
	"1080p scaled to 2160p, legacy LUT, sRGB regamma", 3840, 2160, 1920, 1080,
	SURFACE_PIXEL_FORMAT_GRPH_ABGR2101010, DITHER_OPTION_DEFAULT, false, true, TF_TYPE_PREDEFINED,
	TRANSFER_FUNCTION_SRGB, TF_TYPE_PREDEFINED, TRANSFER_FUNCTION_SRGB, COLOR_SPACE_SRGB,
	CLAMPING_FULL_RANGE, false };
/* the legacy input gamma LUT is used with 8-bit surfaces only (dce_use_lut()) */
static const struct scen lut_8bit = {
	"desktop 2160p XRGB8888, legacy LUT", 3840, 2160, 3840, 2160, SURFACE_PIXEL_FORMAT_GRPH_ARGB8888,
	DITHER_OPTION_DEFAULT, false, true, TF_TYPE_PREDEFINED, TRANSFER_FUNCTION_SRGB, TF_TYPE_BYPASS,
	TRANSFER_FUNCTION_SRGB, COLOR_SPACE_SRGB, CLAMPING_FULL_RANGE, false };
static const struct scen limited_1080 = {
	"1080p limited range, truncated", 1920, 1080, 1920, 1080, SURFACE_PIXEL_FORMAT_GRPH_ARGB8888,
	DITHER_OPTION_TRUN8, false, false, TF_TYPE_BYPASS, TRANSFER_FUNCTION_LINEAR, TF_TYPE_BYPASS,
	TRANSFER_FUNCTION_LINEAR, COLOR_SPACE_SRGB_LIMITED, CLAMPING_LIMITED_RANGE_8BPC, false };
static const struct scen rgb565_ycbcr = {
	"720p RGB565 to 1080p, YCbCr 709 CSC, spatial dither 6", 1920, 1080, 1280, 720,
	SURFACE_PIXEL_FORMAT_GRPH_RGB565, DITHER_OPTION_SPATIAL6, false, true, TF_TYPE_BYPASS,
	TRANSFER_FUNCTION_LINEAR, TF_TYPE_PREDEFINED, TRANSFER_FUNCTION_SRGB, COLOR_SPACE_YCBCR709,
	CLAMPING_FULL_RANGE, false };
static const struct scen fp16_4k = {
	"2160p FP16, linear", 3840, 2160, 3840, 2160, SURFACE_PIXEL_FORMAT_GRPH_ABGR16161616F,
	DITHER_OPTION_DEFAULT, false, false, TF_TYPE_PREDEFINED, TRANSFER_FUNCTION_LINEAR, TF_TYPE_BYPASS,
	TRANSFER_FUNCTION_LINEAR, COLOR_SPACE_SRGB, CLAMPING_FULL_RANGE, false };
/* the tunnel's stream and plane, without and with the tunnel */
static const struct scen like_tunnel = {
	"2160p as the tunnel, without it", 3840, 2160, 3840, 2160, SURFACE_PIXEL_FORMAT_GRPH_ARGB8888,
	DITHER_OPTION_TRUN8, false, false, TF_TYPE_BYPASS, TRANSFER_FUNCTION_LINEAR, TF_TYPE_BYPASS,
	TRANSFER_FUNCTION_LINEAR, COLOR_SPACE_SRGB, CLAMPING_FULL_RANGE, true };
static const struct scen tunnel_4k = {
	"2160p tunnel", 3840, 2160, 3840, 2160, SURFACE_PIXEL_FORMAT_GRPH_ARGB8888,
	DITHER_OPTION_TRUN8, true, false, TF_TYPE_BYPASS, TRANSFER_FUNCTION_LINEAR, TF_TYPE_BYPASS,
	TRANSFER_FUNCTION_LINEAR, COLOR_SPACE_SRGB, CLAMPING_FULL_RANGE, true };
static const struct scen tunnel_1080 = {
	"1080p tunnel", 1920, 1080, 1920, 1080, SURFACE_PIXEL_FORMAT_GRPH_ARGB8888,
	DITHER_OPTION_TRUN8, true, false, TF_TYPE_BYPASS, TRANSFER_FUNCTION_LINEAR, TF_TYPE_BYPASS,
	TRANSFER_FUNCTION_LINEAR, COLOR_SPACE_SRGB, CLAMPING_FULL_RANGE, true };

static const struct scen *const normal[] = {
	&desktop_4k, &lut_8bit, &lut_scaled, &limited_1080, &rgb565_ycbcr, &fp16_4k, &like_tunnel };

/* Ordinary scenarios, each programmed with the update bits of a full update and then without. */
static int run_normal(const char *path)
{
	unsigned int li, si;
	int pass;

	fake_log = fopen(path, "w");
	if (!fake_log)
		return 2;
	for (li = 0; li < ARRAY_SIZE(layouts); li++) {
		struct rig r;

		rig_make(&r, &layouts[li]);
		fake_reset();
		for (si = 0; si < ARRAY_SIZE(normal); si++)
			for (pass = 0; pass < 2; pass++) {
				fprintf(fake_log, "== %s, %s, %s\n", layouts[li].name, normal[si]->name,
					pass ? "no update bits" : "full update");
				rig_build(&r, normal[si], !pass);
				rig_program(&r);
			}
	}
	fprintf(fake_log, "== end: %lu writes, %lu to unlisted registers, %lu reads of them, %lu out of range, %d warnings\n",
		fake_writes, fake_zero_writes, fake_zero_reads, fake_out_of_range, shim_warnings);
	fclose(fake_log);
	fake_log = NULL;
	printf("normal scenarios: %lu register writes logged to %s\n", fake_writes, path);
	return 0;
}

#ifdef HADES_NEW

static uint32_t field(uint32_t reg, uint32_t mask, uint8_t shift)
{
	CHECK(reg != 0, "a register of the check is not listed (address 0)");
	CHECK(mask != 0, "a field of the check is not listed (mask 0)");
	return (fake_regs[reg] & mask) >> shift;
}

#define IPPF(r, reg, f) field(TO_DCE_IPP((r)->ipp)->regs->reg, TO_DCE_IPP((r)->ipp)->ipp_mask->f, \
			     TO_DCE_IPP((r)->ipp)->ipp_shift->f)
#define XFMF(r, reg, f) field(TO_DCE_TRANSFORM((r)->xfm)->regs->reg, \
			     TO_DCE_TRANSFORM((r)->xfm)->xfm_mask->f, TO_DCE_TRANSFORM((r)->xfm)->xfm_shift->f)
#define OPPF(r, reg, f) field(TO_DCE110_OPP((r)->opp)->regs->reg, TO_DCE110_OPP((r)->opp)->opp_mask->f, \
			     TO_DCE110_OPP((r)->opp)->opp_shift->f)
#define SEF(r, reg, f) field(DCE110STRENC_FROM_STRENC((r)->se)->regs->reg, \
			    DCE110STRENC_FROM_STRENC((r)->se)->se_mask->f, \
			    DCE110STRENC_FROM_STRENC((r)->se)->se_shift->f)

#define HWSF(r, reg, f) field((r)->dc->hwseq->regs->reg, (r)->dc->hwseq->masks->f, (r)->dc->hwseq->shifts->f)

/*
 * What a VBIOS may leave in the stages that DC never programs on DCE and the tunnel sets (linux-9888):
 * the SuperAA degamma and regamma of blender 0 on, with PTI_ENABLE (which the tunnel keeps), and the line
 * buffer's colour keyer with its replacement on. A test where they were 0 would not see the tunnel
 * clear them, nor give them back.
 */
#define VBIOS_BLND_CONTROL2 0x181u
#define VBIOS_LB_KEYER 0x101u

static void vbios_presets(struct rig *r)
{
	fake_regs[r->dc->hwseq->regs->BLND_CONTROL2[0]] = VBIOS_BLND_CONTROL2;
	fake_regs[TO_DCE_TRANSFORM(r->xfm)->regs->LB_KEYER_COLOR_CTRL] = VBIOS_LB_KEYER;
}

/* the registers in which the tunnel may differ from the same stream without it; must: it does */
struct named { const char *name; uint32_t addr; bool may; };

/*
 * Hades (linux-9281): the registers of the legacy input gamma LUT, which the input path lut-identity writes
 * and nothing reads while the LUT is in bypass: DC leaves a LUT it wrote in them when the LUT goes to
 * bypass, and so does the tunnel when it ends
 */
static bool lut_register(const struct rig *r, uint32_t addr)
{
	const struct dce_ipp_registers *ir = TO_DCE_IPP(r->ipp)->regs;

	return addr && (addr == ir->DC_LUT_WRITE_EN_MASK || addr == ir->DC_LUT_RW_MODE ||
			addr == ir->DC_LUT_CONTROL || addr == ir->DC_LUT_RW_INDEX ||
			addr == ir->DC_LUT_SEQ_COLOR || addr == ir->DCFE_MEM_PWR_CTRL);
}

static int tunnel_registers(const struct rig *r, struct named *out)
{
	const struct dce_ipp_registers *ir = TO_DCE_IPP(r->ipp)->regs;
	const struct dce_transform_registers *xr = TO_DCE_TRANSFORM(r->xfm)->regs;
	int n = 0;

	/*
	 * the input path (x86/linux-9280, 9281): the prescale at unity (0x2000) instead of 0x2020; as DC
	 * (0x2020: nothing changes); or the LUT on (its registers may differ) with the prescale in bypass
	 */
	switch (t_input) {
	case DC_BYTE_TUNNEL_INPUT_PRESCALE_UNITY:
		out[n++] = (struct named){ "PRESCALE_VALUES_GRPH_R", ir->PRESCALE_VALUES_GRPH_R };
		out[n++] = (struct named){ "PRESCALE_VALUES_GRPH_G", ir->PRESCALE_VALUES_GRPH_G };
		out[n++] = (struct named){ "PRESCALE_VALUES_GRPH_B", ir->PRESCALE_VALUES_GRPH_B };
		break;
	case DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY:
		out[n++] = (struct named){ "PRESCALE_GRPH_CONTROL", ir->PRESCALE_GRPH_CONTROL };
		out[n++] = (struct named){ "INPUT_GAMMA_CONTROL", ir->INPUT_GAMMA_CONTROL };
		out[n++] = (struct named){ "DC_LUT_WRITE_EN_MASK", ir->DC_LUT_WRITE_EN_MASK, true };
		out[n++] = (struct named){ "DC_LUT_RW_MODE", ir->DC_LUT_RW_MODE, true };
		out[n++] = (struct named){ "DC_LUT_CONTROL", ir->DC_LUT_CONTROL, true };
		out[n++] = (struct named){ "DC_LUT_RW_INDEX", ir->DC_LUT_RW_INDEX, true };
		out[n++] = (struct named){ "DC_LUT_SEQ_COLOR", ir->DC_LUT_SEQ_COLOR, true };
		out[n++] = (struct named){ "DCFE_MEM_PWR_CTRL", ir->DCFE_MEM_PWR_CTRL, true };
		break;
	default:
		break;
	}
	out[n++] = (struct named){ "INPUT_CSC_CONTROL", ir->INPUT_CSC_CONTROL };
	out[n++] = (struct named){ "OUTPUT_CSC_CONTROL", xr->OUTPUT_CSC_CONTROL };
	out[n++] = (struct named){ "LB_DATA_FORMAT", xr->LB_DATA_FORMAT };
	out[n++] = (struct named){ "DENORM_CONTROL", xr->DENORM_CONTROL };
	out[n++] = (struct named){ "OUT_CLAMP_CONTROL_R_CR", xr->OUT_CLAMP_CONTROL_R_CR };
	out[n++] = (struct named){ "OUT_CLAMP_CONTROL_G_Y", xr->OUT_CLAMP_CONTROL_G_Y };
	out[n++] = (struct named){ "OUT_CLAMP_CONTROL_B_CB", xr->OUT_CLAMP_CONTROL_B_CB };
	/* linux-9888: blender 0 fed through, its SuperAA curves off, the line buffer's keyer off */
	out[n++] = (struct named){ "BLND_CONTROL[0]", r->dc->hwseq->regs->BLND_CONTROL[0] };
	out[n++] = (struct named){ "BLND_CONTROL2[0]", r->dc->hwseq->regs->BLND_CONTROL2[0] };
	out[n++] = (struct named){ "LB_KEYER_COLOR_CTRL", xr->LB_KEYER_COLOR_CTRL };
	return n;
}

/* Every field that decides whether the bytes go through, as the tunnel needs it. */
static void check_tunnel_image(struct rig *r, const char *what)
{
	const char *n = r->l->name;
	const struct scaler_data *scl = &r->pipe.plane_res.scl_data;

	/* the input path (x86/linux-9281): never the prescale and the LUT both in bypass */
	if (t_input == DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY) {
		CHECK(IPPF(r, PRESCALE_GRPH_CONTROL, GRPH_PRESCALE_BYPASS) == 1, "%s, %s, %s: prescale not in bypass", n,
		      t_input_name[t_input], what);
		CHECK(IPPF(r, INPUT_GAMMA_CONTROL, GRPH_INPUT_GAMMA_MODE) == 0, "%s, %s, %s: input gamma LUT not on", n,
		      t_input_name[t_input], what);
		CHECK(IPPF(r, DC_LUT_CONTROL, DC_LUT_DATA_R_FORMAT) == 3 && IPPF(r, DC_LUT_CONTROL, DC_LUT_DATA_G_FORMAT) == 3 &&
		      IPPF(r, DC_LUT_CONTROL, DC_LUT_DATA_B_FORMAT) == 3, "%s, %s, %s: the LUT not in format 3 (u0.12)", n,
		      t_input_name[t_input], what);
		CHECK(IPPF(r, DC_LUT_WRITE_EN_MASK, DC_LUT_WRITE_EN_MASK) == 7 && IPPF(r, DC_LUT_RW_MODE, DC_LUT_RW_MODE) == 0,
		      "%s, %s, %s: the LUT not written in 256-entry mode, all components", n, t_input_name[t_input], what);
		CHECK(!TO_DCE_IPP(r->ipp)->regs->DCFE_MEM_PWR_CTRL ||
		      IPPF(r, DCFE_MEM_PWR_CTRL, DCP_LUT_MEM_PWR_DIS) == 0,
		      "%s, %s, %s: the LUT memory left forced on", n, t_input_name[t_input], what);
	} else {
		const uint32_t scale = t_input == DC_BYTE_TUNNEL_INPUT_PRESCALE_8BIT ? 0x2020 : 0x2000;

		CHECK(IPPF(r, PRESCALE_GRPH_CONTROL, GRPH_PRESCALE_BYPASS) == 0, "%s, %s, %s: prescale in bypass", n,
		      t_input_name[t_input], what);
		CHECK(IPPF(r, PRESCALE_VALUES_GRPH_R, GRPH_PRESCALE_SCALE_R) == scale &&
		      IPPF(r, PRESCALE_VALUES_GRPH_G, GRPH_PRESCALE_SCALE_G) == scale &&
		      IPPF(r, PRESCALE_VALUES_GRPH_B, GRPH_PRESCALE_SCALE_B) == scale &&
		      IPPF(r, PRESCALE_VALUES_GRPH_R, GRPH_PRESCALE_BIAS_R) == 0 &&
		      IPPF(r, PRESCALE_VALUES_GRPH_G, GRPH_PRESCALE_BIAS_G) == 0 &&
		      IPPF(r, PRESCALE_VALUES_GRPH_B, GRPH_PRESCALE_BIAS_B) == 0,
		      "%s, %s, %s: prescale not at %#x (red scale %#x)", n, t_input_name[t_input], what, scale,
		      IPPF(r, PRESCALE_VALUES_GRPH_R, GRPH_PRESCALE_SCALE_R));
		CHECK(IPPF(r, INPUT_GAMMA_CONTROL, GRPH_INPUT_GAMMA_MODE) == 1, "%s, %s, %s: input gamma LUT not in bypass",
		      n, t_input_name[t_input], what);
	}
	CHECK(r->ipp->byte_passthrough_input == t_input, "%s, %s: the IPP says input path %u, not %s", n, what,
	      r->ipp->byte_passthrough_input, t_input_name[t_input]);
	CHECK(IPPF(r, INPUT_CSC_CONTROL, INPUT_CSC_GRPH_MODE) == 0, "%s, %s: graphics input CSC not in bypass", n, what);
	CHECK(IPPF(r, DEGAMMA_CONTROL, GRPH_DEGAMMA_MODE) == 0, "%s, %s: degamma not in bypass", n, what);
	CHECK(XFMF(r, GAMUT_REMAP_CONTROL, GRPH_GAMUT_REMAP_MODE) == 0, "%s, %s: gamut remap on", n, what);
	CHECK(XFMF(r, REGAMMA_CONTROL, GRPH_REGAMMA_MODE) == 0, "%s, %s: regamma not in bypass", n, what);
	CHECK(XFMF(r, OUTPUT_CSC_CONTROL, OUTPUT_CSC_GRPH_MODE) == 0, "%s, %s: output CSC in mode %u, not bypass",
	      n, what, XFMF(r, OUTPUT_CSC_CONTROL, OUTPUT_CSC_GRPH_MODE));
	CHECK(XFMF(r, DENORM_CONTROL, DENORM_MODE) == 0, "%s, %s: denormalisation %u, not unity", n, what,
	      XFMF(r, DENORM_CONTROL, DENORM_MODE));
	CHECK(XFMF(r, OUT_CLAMP_CONTROL_R_CR, OUT_CLAMP_MIN_R_CR) == 0 &&
	      XFMF(r, OUT_CLAMP_CONTROL_R_CR, OUT_CLAMP_MAX_R_CR) == 0x3fc0 &&
	      XFMF(r, OUT_CLAMP_CONTROL_G_Y, OUT_CLAMP_MIN_G_Y) == 0 &&
	      XFMF(r, OUT_CLAMP_CONTROL_G_Y, OUT_CLAMP_MAX_G_Y) == 0x3fc0 &&
	      XFMF(r, OUT_CLAMP_CONTROL_B_CB, OUT_CLAMP_MIN_B_CB) == 0 &&
	      XFMF(r, OUT_CLAMP_CONTROL_B_CB, OUT_CLAMP_MAX_B_CB) == 0x3fc0,
	      "%s, %s: the DCP clamp is not at 8 bits", n, what);
	CHECK(XFMF(r, OUT_ROUND_CONTROL, OUT_ROUND_TRUNC_MODE) == 4, "%s, %s: DCP round/truncate %u, not truncation to u0.8",
	      n, what, XFMF(r, OUT_ROUND_CONTROL, OUT_ROUND_TRUNC_MODE));
	CHECK(XFMF(r, DCP_SPATIAL_DITHER_CNTL, DCP_SPATIAL_DITHER_EN) == 0, "%s, %s: DCP dither on", n, what);
	CHECK(XFMF(r, LB_DATA_FORMAT, PIXEL_DEPTH) == 1, "%s, %s: line buffer depth %u, not 24 bpp", n, what,
	      XFMF(r, LB_DATA_FORMAT, PIXEL_DEPTH));
	CHECK(XFMF(r, SCL_MODE, SCL_MODE) == 0, "%s, %s: scaler not in bypass", n, what);
	CHECK(OPPF(r, FMT_BIT_DEPTH_CONTROL, FMT_TRUNCATE_EN) == 1 &&
	      OPPF(r, FMT_BIT_DEPTH_CONTROL, FMT_TRUNCATE_DEPTH) == 1 &&
	      OPPF(r, FMT_BIT_DEPTH_CONTROL, FMT_TRUNCATE_MODE) == 0, "%s, %s: formatter not truncating to 8 bits", n, what);
	CHECK(OPPF(r, FMT_BIT_DEPTH_CONTROL, FMT_SPATIAL_DITHER_EN) == 0 &&
	      OPPF(r, FMT_BIT_DEPTH_CONTROL, FMT_TEMPORAL_DITHER_EN) == 0, "%s, %s: formatter dither on", n, what);
	CHECK(OPPF(r, FMT_CLAMP_CNTL, FMT_CLAMP_DATA_EN) == 0 &&
	      OPPF(r, FMT_CLAMP_CNTL, FMT_CLAMP_COLOR_FORMAT) == 0, "%s, %s: formatter clamp on", n, what);
	CHECK(OPPF(r, FMT_CONTROL, FMT_PIXEL_ENCODING) == 0, "%s, %s: formatter not RGB", n, what);
	/* the pipe state the registers came from */
	CHECK(scl->lb_params.depth == LB_PIXEL_DEPTH_24BPP, "%s, %s: scaler data with the line buffer at %d", n, what,
	      scl->lb_params.depth);
	CHECK(scl->taps.h_taps == 1 && scl->taps.v_taps == 1, "%s, %s: taps %u/%u", n, what, scl->taps.h_taps,
	      scl->taps.v_taps);
	CHECK(r->ipp->byte_passthrough, "%s, %s: the IPP does not say it is in passthrough", n, what);
	/* linux-9888 */
	CHECK(HWSF(r, BLND_CONTROL[0], BLND_FEEDTHROUGH_EN) == 1 && HWSF(r, BLND_CONTROL[0], BLND_MODE) == 0 &&
	      HWSF(r, BLND_CONTROL[0], BLND_ALPHA_MODE) == 2 && HWSF(r, BLND_CONTROL[0], BLND_MULTIPLIED_MODE) == 0,
	      "%s, %s: blender 0 not the current pipe fed through (control %#x)", n, what,
	      fake_regs[r->dc->hwseq->regs->BLND_CONTROL[0]]);
	CHECK(HWSF(r, BLND_CONTROL2[0], BLND_SUPERAA_DEGAMMA_EN) == 0 &&
	      HWSF(r, BLND_CONTROL2[0], BLND_SUPERAA_REGAMMA_EN) == 0,
	      "%s, %s: a SuperAA curve of blender 0 on (control2 %#x)", n, what,
	      fake_regs[r->dc->hwseq->regs->BLND_CONTROL2[0]]);
	CHECK(fake_regs[r->dc->hwseq->regs->BLND_CONTROL2[0]] == (VBIOS_BLND_CONTROL2 & ~0x180u),
	      "%s, %s: blender 0 control2 %#x, not the VBIOS value without the two curves", n, what,
	      fake_regs[r->dc->hwseq->regs->BLND_CONTROL2[0]]);
	CHECK(XFMF(r, LB_KEYER_COLOR_CTRL, LB_KEYER_COLOR_EN) == 0 &&
	      XFMF(r, LB_KEYER_COLOR_CTRL, LB_KEYER_COLOR_REP_EN) == 0,
	      "%s, %s: the line buffer's keyer on (%#x)", n, what,
	      fake_regs[TO_DCE_TRANSFORM(r->xfm)->regs->LB_KEYER_COLOR_CTRL]);
}

/* The AVI InfoFrame and the Dolby VSIF in the registers of the stream encoder. */
static void check_infoframes(struct rig *r, const char *what)
{
	const struct dce110_stream_encoder *e = DCE110STRENC_FROM_STRENC(r->se);
	const struct dc_stream_state *st = r->pipe.stream;
	const uint8_t *v = st->vsp_infopacket.sb, *a = st->avi_infopacket.sb;
	const char *n = r->l->name;
	uint32_t w;
	int i;

	CHECK(fake_regs[e->regs->AFMT_GENERIC_HDR] == (0x81u | 0x01u << 8 | 0x1bu << 16),
	      "%s, %s: generic packet header %#x", n, what, fake_regs[e->regs->AFMT_GENERIC_HDR]);
	for (i = 0; i < 7; i++) {
		const uint32_t *g = &e->regs->AFMT_GENERIC_0;

		w = v[4 * i] | v[4 * i + 1] << 8 | v[4 * i + 2] << 16 | (uint32_t)v[4 * i + 3] << 24;
		CHECK(fake_regs[g[i]] == w, "%s, %s: AFMT_GENERIC_%d %#x, the VSIF has %#x", n, what, i,
		      fake_regs[g[i]], w);
	}
	CHECK(v[27] == 0x5a && (fake_regs[e->regs->AFMT_GENERIC_6] >> 24) == 0x5a,
	      "%s, %s: the 27th payload byte of the VSIF is not in generic packet 0", n, what);
	CHECK(SEF(r, HDMI_GENERIC_PACKET_CONTROL0, HDMI_GENERIC0_CONT) == 1 &&
	      SEF(r, HDMI_GENERIC_PACKET_CONTROL0, HDMI_GENERIC0_SEND) == 1 &&
	      SEF(r, HDMI_GENERIC_PACKET_CONTROL0, HDMI_GENERIC0_LINE) == 2,
	      "%s, %s: generic packet 0 not sent every frame", n, what);
	for (i = 0; i < 3; i++) {
		const uint32_t *ai = &e->regs->AFMT_AVI_INFO0;

		w = a[4 * i] | a[4 * i + 1] << 8 | a[4 * i + 2] << 16 | (uint32_t)a[4 * i + 3] << 24;
		CHECK(fake_regs[ai[i]] == w, "%s, %s: AFMT_AVI_INFO%d %#x, the AVI InfoFrame has %#x", n, what, i,
		      fake_regs[ai[i]], w);
	}
	w = a[12] | a[13] << 8 | a[14] << 16 | 2u << 24;
	CHECK(fake_regs[e->regs->AFMT_AVI_INFO3] == w, "%s, %s: AFMT_AVI_INFO3 %#x, expected %#x", n, what,
	      fake_regs[e->regs->AFMT_AVI_INFO3], w);
	CHECK(SEF(r, HDMI_INFOFRAME_CONTROL0, HDMI_AVI_INFO_SEND) == 1 &&
	      SEF(r, HDMI_INFOFRAME_CONTROL0, HDMI_AVI_INFO_CONT) == 1, "%s, %s: AVI InfoFrame not sent", n, what);
}

/*
 * linux-9888: the read back of the other stages up to the HDMI encoder, and the verdict of amdgpu_dm on
 * it: as set and as DC programs them, then each stage changed in its register (so that the read path
 * is measured too), found and named.
 */
static void check_stages(struct rig *r, const char *what)
{
	struct dce_hwseq *h = r->dc->hwseq;
	struct dce_transform *x = TO_DCE_TRANSFORM(r->xfm);
	struct dce_ipp *ip = TO_DCE_IPP(r->ipp);
	struct dce110_opp *o = TO_DCE110_OPP(r->opp);
	struct dce110_stream_encoder *e = DCE110STRENC_FROM_STRENC(r->se);
	struct dce_mem_input *m = TO_DCE_MEM_INPUT(r->mi);
	struct dc_byte_tunnel_readback rb;
	const char *n = r->l->name;
	char why[512];
	uint32_t a, keep;
	unsigned int k;

	CHECK(dc_stream_read_byte_tunnel(r->dc, r->pipe.stream, &rb), "%s, %s: no read back", n, what);
	CHECK(rb.mi_read && rb.cursor_read && rb.dcp_extra_read && rb.lb_keyer_read && rb.scl_extra_read &&
	      rb.blnd_read && rb.fmt_extra_read && rb.enc_read,
	      "%s, %s: a stage did not answer (%d %d %d %d %d %d %d %d)", n, what, rb.mi_read, rb.cursor_read,
	      rb.dcp_extra_read, rb.lb_keyer_read, rb.scl_extra_read, rb.blnd_read, rb.fmt_extra_read, rb.enc_read);
	CHECK(rb.blnd_inst == 0 && rb.blnd_control2_before == VBIOS_BLND_CONTROL2 &&
	      rb.blnd_control2_set == (VBIOS_BLND_CONTROL2 & ~0x180u) && rb.blnd_control2 == rb.blnd_control2_set,
	      "%s, %s: blender control2 found %#x, set %#x, reads %#x", n, what, rb.blnd_control2_before,
	      rb.blnd_control2_set, rb.blnd_control2);
	CHECK(!(rb.blnd_control_dc & h->masks->BLND_FEEDTHROUGH_EN) &&
	      rb.blnd_control_set == (rb.blnd_control_dc | h->masks->BLND_FEEDTHROUGH_EN) &&
	      rb.blnd_control == rb.blnd_control_set,
	      "%s, %s: blender control as DC left it %#x, set %#x, reads %#x", n, what, rb.blnd_control_dc,
	      rb.blnd_control_set, rb.blnd_control);
	CHECK(rb.lb_keyer_before == VBIOS_LB_KEYER && rb.lb_keyer_set == 0 && rb.lb_keyer == 0,
	      "%s, %s: line buffer keyer found %#x, set %#x, reads %#x", n, what, rb.lb_keyer_before,
	      rb.lb_keyer_set, rb.lb_keyer);
	CHECK(rb.grph_depth == 2 && rb.grph_format == 0 && rb.grph_expansion == 1 && !rb.grph_crossbar_red &&
	      !rb.grph_crossbar_blue, "%s, %s: surface read as %u/%u/%u/%u/%u", n, what, rb.grph_depth,
	      rb.grph_format, rb.grph_expansion, rb.grph_crossbar_red, rb.grph_crossbar_blue);
	CHECK(!amdgpu_dm_dvbridge_dce_stages_why(&rb, why, sizeof(why)),
	      "%s, %s: amdgpu_dm finds the stages wrong: %s", n, what, why);

	/* each stage changed in its register: read, found, named */
	struct { const char *name; uint32_t addr; uint32_t mask; const char *expect; } bad[] = {
		{ "the cursor", ip->regs->CUR_CONTROL, ip->ipp_mask->CURSOR_EN, "the cursor is on" },
		{ "the line buffer's keyer", x->regs->LB_KEYER_COLOR_CTRL, x->xfm_mask->LB_KEYER_COLOR_REP_EN,
		  "line buffer keyer 0x100, not 0" },
		{ "a SuperAA degamma", h->regs->BLND_CONTROL2[0], h->masks->BLND_SUPERAA_DEGAMMA_EN,
		  "blender 0 control2" },
		{ "a SuperAA regamma", h->regs->BLND_CONTROL2[0], h->masks->BLND_SUPERAA_REGAMMA_EN,
		  "blender 0 control2" },
		{ "a blender not fed through", h->regs->BLND_CONTROL[0], h->masks->BLND_FEEDTHROUGH_EN,
		  "blender 0 control" },
		{ "a global gain", h->regs->BLND_CONTROL[0], 0xffu, "blender 0 control" },
		{ "a chroma subsampling", o->regs->FMT_CONTROL, o->opp_mask->FMT_SUBSAMPLING_MODE,
		  "formatter subsampling" },
		{ "a chroma bit reduction bypass", o->regs->FMT_CONTROL, o->opp_mask->FMT_CBCR_BIT_REDUCTION_BYPASS,
		  "chroma bit reduction bypass 1" },
		{ "deep colour", e->regs->HDMI_CONTROL, e->se_mask->HDMI_DEEP_COLOR_ENABLE, "deep colour 1" },
		{ "a deep colour depth", e->regs->HDMI_CONTROL, e->se_mask->HDMI_DEEP_COLOR_DEPTH, "deep colour 0 (depth 3)" },
		{ "AV mute", e->regs->HDMI_GC, e->se_mask->HDMI_GC_AVMUTE, "AV mute" },
		{ "a red crossbar", m->regs->GRPH_SWAP_CNTL, m->masks->GRPH_RED_CROSSBAR, "crossbars 3/0" },
		{ "a dynamic expansion of the surface", m->regs->GRPH_CONTROL, m->masks->GRPH_COLOR_EXPANSION_MODE,
		  "expansion 0" },
	};
	for (k = 0; k < ARRAY_SIZE(bad); k++) {
		a = bad[k].addr;
		CHECK(a != 0 && bad[k].mask != 0, "%s, %s: %s is not listed", n, what, bad[k].name);
		if (!a)
			continue;
		keep = fake_regs[a];
		fake_regs[a] ^= bad[k].mask;
		CHECK(dc_stream_read_byte_tunnel(r->dc, r->pipe.stream, &rb), "%s, %s: no read back", n, what);
		CHECK(amdgpu_dm_dvbridge_dce_stages_why(&rb, why, sizeof(why)) && strstr(why, bad[k].expect),
		      "%s, %s: amdgpu_dm does not find %s in the read back (%s)", n, what, bad[k].name, why);
		fake_regs[a] = keep;
	}
	/* the pixel encoding and colour format of the TMDS link, in the register DC writes them to */
	a = e->regs->TMDS_CNTL ? e->regs->TMDS_CNTL : e->regs->DIG_FE_CNTL;
	keep = fake_regs[a];
	fake_regs[a] ^= e->se_mask->TMDS_PIXEL_ENCODING;
	CHECK(dc_stream_read_byte_tunnel(r->dc, r->pipe.stream, &rb) &&
	      amdgpu_dm_dvbridge_dce_stages_why(&rb, why, sizeof(why)) && strstr(why, "pixel encoding 1"),
	      "%s, %s: amdgpu_dm does not find a 4:2:2 TMDS link (%s)", n, what, why);
	fake_regs[a] = keep;
	/* each stage that did not answer */
	for (k = 0; k < 8; k++) {
		bool *flag[8];

		CHECK(dc_stream_read_byte_tunnel(r->dc, r->pipe.stream, &rb), "%s, %s: no read back", n, what);
		flag[0] = &rb.mi_read;
		flag[1] = &rb.cursor_read;
		flag[2] = &rb.dcp_extra_read;
		flag[3] = &rb.lb_keyer_read;
		flag[4] = &rb.scl_extra_read;
		flag[5] = &rb.blnd_read;
		flag[6] = &rb.fmt_extra_read;
		flag[7] = &rb.enc_read;
		*flag[k] = false;
		CHECK(amdgpu_dm_dvbridge_dce_stages_why(&rb, why, sizeof(why)) && strstr(why, "not every stage"),
		      "%s, %s: amdgpu_dm does not see stage %u that did not answer (%s)", n, what, k, why);
	}
}

/* The read back of dc_stream_read_byte_tunnel(), and the verdict of amdgpu_dm on it. */
static void check_readback(struct rig *r, const char *what)
{
	struct dc_byte_tunnel_readback rb;
	const char *n = r->l->name;
	char why[384], expect[96];
	uint32_t csc = TO_DCE_IPP(r->ipp)->regs->INPUT_CSC_CONTROL;
	uint32_t keep;

	CHECK(dc_stream_read_byte_tunnel(r->dc, r->pipe.stream, &rb), "%s, %s: no read back", n, what);
	CHECK(rb.ipp_read && rb.xfm_read && rb.opp_read && rb.input_csc_read, "%s, %s: a block did not answer", n, what);
	CHECK(rb.input_csc_mode_before == 2, "%s, %s: the input CSC was found in mode %u, the VBIOS left 2", n, what,
	      rb.input_csc_mode_before);
	/* the input path (x86/linux-9281): asked for, programmed, and what makes it */
	CHECK(rb.input == t_input && rb.input_asked == t_input, "%s, %s, %s: the read back says input path %u, asked %u",
	      n, t_input_name[t_input], what, rb.input, rb.input_asked);
	CHECK(rb.prescale_select_read && rb.prescale_select == 0 && rb.prescale_sign == 0,
	      "%s, %s: the prescale's input select %u (read %d) and signs %#x, not unsigned fixed point", n, what,
	      rb.prescale_select, rb.prescale_select_read, rb.prescale_sign);
	if (t_input == DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY) {
		struct dc_byte_tunnel_readback bad = rb;

		CHECK(rb.prescale_bypass == 1 && rb.input_gamma_mode == 0 && rb.lut_format[0] == 3 &&
		      rb.lut_format[1] == 3 && rb.lut_format[2] == 3,
		      "%s, %s, %s: the read back does not hold the LUT on, the prescale in bypass", n,
		      t_input_name[t_input], what);
		/* both in bypass (LibreELEC Hades 1.0 to 1.3.2), a LUT in another format, the prescale on */
		bad.input_gamma_mode = 1;
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) &&
		      strstr(why, "input gamma LUT in mode 1, not on"),
		      "%s, %s: amdgpu_dm does not see the LUT in bypass (%s)", n, what, why);
		bad = rb;
		bad.lut_format[2] = 0;
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) &&
		      strstr(why, "input gamma LUT of blue in format 0, not u0.12"),
		      "%s, %s: amdgpu_dm does not see the LUT in format 0 (%s)", n, what, why);
		bad = rb;
		bad.prescale_bypass = 0;
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) && strstr(why, "prescale not in bypass"),
		      "%s, %s: amdgpu_dm does not see the prescale on (%s)", n, what, why);
	} else {
		const uint32_t scale = t_input == DC_BYTE_TUNNEL_INPUT_PRESCALE_8BIT ? 0x2020 : 0x2000;
		const uint32_t other = scale == 0x2000 ? 0x2020 : 0x2000;
		struct dc_byte_tunnel_readback bad = rb;

		CHECK(rb.prescale_scale[0] == scale && rb.prescale_scale[1] == scale && rb.prescale_scale[2] == scale &&
		      !rb.prescale_bias[0] && !rb.prescale_bias[1] && !rb.prescale_bias[2] && rb.prescale_bypass == 0,
		      "%s, %s, %s: the read back does not hold the prescale values", n, t_input_name[t_input], what);
		/* a prescale in bypass, as before x86/linux-9280, and one at the other scale are found */
		bad.prescale_bypass = 1;
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) && strstr(why, "prescale in bypass"),
		      "%s, %s: amdgpu_dm does not see a prescale in bypass (%s)", n, what, why);
		bad = rb;
		bad.prescale_scale[1] = other;
		snprintf(expect, sizeof(expect), "prescale of green scale %#x and bias 0, not %s", other,
			 scale == 0x2000 ? "unity" : "0x2020");
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) && strstr(why, expect),
		      "%s, %s: amdgpu_dm does not see a prescale of %#x (%s)", n, what, other, why);
		bad = rb;
		bad.prescale_bias[2] = 1;
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) && strstr(why, "prescale of blue"),
		      "%s, %s: amdgpu_dm does not see a prescale bias (%s)", n, what, why);
		bad = rb;
		bad.input_gamma_mode = 0;
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) && strstr(why, "input gamma LUT on"),
		      "%s, %s: amdgpu_dm does not see the LUT on (%s)", n, what, why);
	}
	{
		/* an input path other than the one asked for, none, and a prescale that takes floating point */
		struct dc_byte_tunnel_readback bad = rb;

		bad.input = (t_input + 1) % DC_BYTE_TUNNEL_INPUT_NONE;
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) && strstr(why, "asked for"),
		      "%s, %s: amdgpu_dm does not see another input path than the one asked for (%s)", n, what, why);
		bad = rb;
		bad.input = bad.input_asked = DC_BYTE_TUNNEL_INPUT_NONE;
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) && strstr(why, "input path none"),
		      "%s, %s: amdgpu_dm does not see a pipe without an input path (%s)", n, what, why);
		bad = rb;
		bad.prescale_select = 1;
		CHECK(amdgpu_dm_dvbridge_dce_readback_why(&bad, why, sizeof(why)) && strstr(why, "input select 1"),
		      "%s, %s: amdgpu_dm does not see a prescale that takes floating point (%s)", n, what, why);
	}
	CHECK(rb.lb_pixel_depth == 1 && rb.output_csc_mode == 0 &&
	      rb.clamp_max[1] == 0x3fc0 && rb.round_trunc_mode == 4 && rb.fmt_truncate_en == 1,
	      "%s, %s: the read back does not hold the registers", n, what);
	CHECK(!amdgpu_dm_dvbridge_dce_readback_why(&rb, why, sizeof(why)), "%s, %s: amdgpu_dm finds the read back wrong: %s",
	      n, what, why);
	/* a graphics input CSC that something else turned on afterwards is found */
	keep = fake_regs[csc];
	fake_regs[csc] = (keep & ~3u) | 1;
	CHECK(dc_stream_read_byte_tunnel(r->dc, r->pipe.stream, &rb), "%s, %s: no read back", n, what);
	CHECK(amdgpu_dm_dvbridge_dce_readback_why(&rb, why, sizeof(why)) && strstr(why, "input CSC in mode 1"),
	      "%s, %s: amdgpu_dm does not see an input CSC in mode 1 in the read back (%s)", n, what, why);
	fake_regs[csc] = keep;
	/* ... and a line buffer at 30 bpp, an output CSC, a formatter that dithers */
	rb.lb_pixel_depth = 0;
	rb.output_csc_mode = 4;
	rb.fmt_spatial_dither_en = 1;
	rb.input_csc_mode = 0;
	CHECK(amdgpu_dm_dvbridge_dce_readback_why(&rb, why, sizeof(why)) && strstr(why, "line buffer depth 0") &&
	      strstr(why, "output CSC mode 4") && strstr(why, "formatter dither"),
	      "%s, %s: amdgpu_dm misses a bad line buffer, output CSC or dither in the read back (%s)", n, what, why);
	check_stages(r, what);
}

/* amdgpu_dm's check of the validated pipe: this one is good; each change of it, refused and named. */
static void check_dm_pipe(struct rig *r, const char *what)
{
	struct dc_state *ctx = r->dc->current_state;
	struct pipe_ctx *p = &ctx->res_ctx.pipe_ctx[0];
	struct pipe_ctx keep = *p;
	struct pipe_ctx other;
	struct dc_stream_state *st = p->stream;
	struct dc_stream_state st_keep = *st;
	struct input_pixel_processor ipp_nocsc;
	const char *n = r->l->name;
	char why[384];

	CHECK(!amdgpu_dm_dvbridge_dce_pipe_why(ctx, st, why, sizeof(why)), "%s, %s: amdgpu_dm refuses a good pipe: %s",
	      n, what, why);

#define BAD(change, expect, label) do { \
		change; \
		CHECK(amdgpu_dm_dvbridge_dce_pipe_why(ctx, st, why, sizeof(why)) && strstr(why, expect), \
		      "%s, %s: amdgpu_dm does not refuse %s (%s)", n, what, label, why); \
		*p = keep; *st = st_keep; \
	} while (0)

	BAD(p->plane_res.scl_data.lb_params.depth = LB_PIXEL_DEPTH_30BPP, "line buffer at 30 bpp", "a 30 bpp line buffer");
	BAD(p->plane_res.scl_data.taps.v_taps = 2, "scaler not at 1:1", "two vertical taps");
	BAD(p->plane_res.scl_data.ratios.horz = dc_fixpt_from_fraction(1, 2), "scaler not at 1:1", "a 1:2 ratio");
	BAD(p->plane_res.scl_data.viewport.x = 8, "viewport", "a viewport offset");
	BAD(p->plane_res.scl_data.recout.width -= 16, "viewport", "a smaller recout");
	BAD(st->bit_depth_params.flags.SPATIAL_DITHER_ENABLED = 1, "bit depth reduction", "spatial dither");
	BAD(st->bit_depth_params.flags.TRUNCATE_DEPTH = 2, "bit depth reduction", "truncation to 10 bits");
	BAD(st->bit_depth_params.flags.FRAME_MODULATION_ENABLED = 1, "bit depth reduction", "frame modulation");
	BAD(st->clamping.clamping_level = CLAMPING_LIMITED_RANGE_8BPC, "formatter clamp", "a limited range clamp");
	BAD(st->byte_tunnel = false, "not a byte tunnel", "a stream DC does not treat as the tunnel");
	BAD(st->byte_tunnel_input = DC_BYTE_TUNNEL_INPUT_NONE, "no graphics input path chosen (amdgpu.dvbridge_dce_input=none)",
	    "a tunnel without an input path");
	BAD(p->bottom_pipe = &other, "second plane", "a second plane");
	BAD(p->plane_state = NULL, "no plane", "a pipe without its plane");
	memset(&other, 0, sizeof(other));
	BAD((other.stream = st, ctx->res_ctx.pipe_ctx[1] = other), "2 pipes", "a second pipe on the stream");
	ctx->res_ctx.pipe_ctx[1].stream = NULL;
	ipp_nocsc = *r->ipp;
	ipp_nocsc.byte_passthrough_capable = false;
	BAD(p->plane_res.ipp = &ipp_nocsc, "lacks the graphics input CSC", "an IPP without the input CSC");
#undef BAD
}

static void snapshot(uint32_t *to)
{
	memcpy(to, fake_regs, sizeof(fake_regs));
}

/* the registers whose value differs between two images */
static int image_diff(const uint32_t *a, const uint32_t *b, uint32_t *addrs, int max)
{
	int n = 0;
	uint32_t i;

	for (i = 0; i < FAKE_REGS; i++)
		if (a[i] != b[i]) {
			if (n < max)
				addrs[n] = i;
			n++;
		}
	return n;
}

/*
 * Hades (linux-9281): the tunnel programmed with the writes to the sequential port of the LUT watched: with
 * lut-identity, 768 of them, entry i at i << 8 for red, green and blue, from index 0; with the
 * prescale, none (a LUT written there would be the plane's gamma, which the tunnel never takes)
 */
static void program_watched(struct rig *r, const char *what)
{
	const char *n = r->l->name;
	unsigned int i, bad = 0;

	fake_watch_addr = TO_DCE_IPP(r->ipp)->regs->DC_LUT_SEQ_COLOR;
	fake_watch_n = 0;
	rig_program(r);
	fake_watch_addr = 0;
	if (t_input != DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY) {
		CHECK(fake_watch_n == 0, "%s, %s, %s: %u writes to the LUT", n, t_input_name[t_input], what, fake_watch_n);
		return;
	}
	/* (the front end programs the input path of a tunnel with or without update bits: tunnel_moves) */
	CHECK(fake_watch_n == 768, "%s, %s: %u writes to the LUT, not 768", n, what, fake_watch_n);
	for (i = 0; i < fake_watch_n && i < 768; i++)
		if (fake_watch[i] != (i / 3) << 8)
			bad++;
	CHECK(!bad, "%s, %s: %u entries of the LUT are not the identity (first: %#x)", n, what, bad, fake_watch[0]);
	CHECK(IPPF(r, DC_LUT_RW_INDEX, DC_LUT_RW_INDEX) == 0, "%s, %s: the LUT not written from index 0", n, what);
}

static void tunnel_sequence(const struct layout *l, const struct scen *before, bool bits_in,
			    bool bits_out)
{
	static uint32_t img_off[FAKE_REGS], img_on[FAKE_REGS], img_back[FAKE_REGS];
	struct named expect[24];
	uint32_t diff[64];
	char what[160];
	struct rig r;
	int nexp, nd, i, j;
	uint32_t csc;

	snprintf(what, sizeof(what), "from \"%s\", update bits %s on the way in and %s on the way out",
		 before->name, bits_in ? "full" : "none", bits_out ? "full" : "none");
	rig_make(&r, l);
	fake_reset();
	csc = TO_DCE_IPP(r.ipp)->regs->INPUT_CSC_CONTROL;
	CHECK(csc != 0, "%s: the graphics input CSC is not listed", l->name);
	CHECK(r.ipp->byte_passthrough_capable, "%s: the IPP cannot take the tunnel", l->name);
	fake_regs[csc] = 2;	/* as a VBIOS might leave it: DC never writes it */
	vbios_presets(&r);

	/* the desktop before, then the same stream as the tunnel's without the tunnel: the reference */
	rig_build(&r, before, true);
	rig_program(&r);
	rig_build(&r, &like_tunnel, true);
	rig_program(&r);
	snapshot(img_off);

	/* the tunnel goes on: a new stream and a new plane, maybe without update bits */
	rig_build(&r, &tunnel_4k, bits_in);
	program_watched(&r, what);
	snapshot(img_on);
	check_tunnel_image(&r, what);
	check_infoframes(&r, what);
	check_readback(&r, what);
	check_dm_pipe(&r, what);

	/* exactly these registers, and no other, differ from the same stream without the tunnel */
	nexp = tunnel_registers(&r, expect);
	nd = image_diff(img_off, img_on, diff, ARRAY_SIZE(diff));
	for (i = 0; i < nd && i < (int)ARRAY_SIZE(diff); i++) {
		for (j = 0; j < nexp && expect[j].addr != diff[i]; j++)
			;
		CHECK(j < nexp, "%s, %s: register %#x changed by the tunnel (%#x -> %#x) and should not", l->name, what,
		      diff[i], img_off[diff[i]], img_on[diff[i]]);
	}
	for (j = 0; j < nexp; j++)
		CHECK(expect[j].may || img_off[expect[j].addr] != img_on[expect[j].addr],
		      "%s, %s: %s not changed by the tunnel (%#x)", l->name, what, expect[j].name,
		      img_on[expect[j].addr]);

	/* a second programming of the tunnel, a medium and a full update, changes nothing */
	rig_build(&r, &tunnel_4k, false);
	rig_program(&r);
	nd = image_diff(img_on, fake_regs, diff, ARRAY_SIZE(diff));
	CHECK(nd == 0, "%s, %s: a medium update of the tunnel changed %d registers (first %#x)", l->name, what, nd,
	      nd ? diff[0] : 0);
	rig_build(&r, &tunnel_4k, true);
	rig_program(&r);
	nd = image_diff(img_on, fake_regs, diff, ARRAY_SIZE(diff));
	CHECK(nd == 0, "%s, %s: a full update of the tunnel changed %d registers (first %#x)", l->name, what, nd,
	      nd ? diff[0] : 0);
	check_tunnel_image(&r, what);

	/* and off again: the image of the same stream without the tunnel, the input CSC as it was */
	rig_build(&r, &like_tunnel, bits_out);
	rig_program(&r);
	snapshot(img_back);
	nd = image_diff(img_off, img_back, diff, ARRAY_SIZE(diff));
	for (i = 0; i < nd && i < (int)ARRAY_SIZE(diff); i++)
		CHECK(t_input == DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY && lut_register(&r, diff[i]),
		      "%s, %s: out of the tunnel, register %#x differs from before it (%#x, before %#x)",
		      l->name, what, diff[i], img_back[diff[i]], img_off[diff[i]]);
	CHECK(fake_regs[csc] == 2, "%s, %s: the graphics input CSC is in mode %u out of the tunnel, not 2 as before",
	      l->name, what, fake_regs[csc] & 3);
	CHECK(!r.ipp->byte_passthrough, "%s, %s: the IPP still says it is in passthrough", l->name, what);
	CHECK(fake_regs[r.dc->hwseq->regs->BLND_CONTROL2[0]] == VBIOS_BLND_CONTROL2 &&
	      fake_regs[TO_DCE_TRANSFORM(r.xfm)->regs->LB_KEYER_COLOR_CTRL] == VBIOS_LB_KEYER,
	      "%s, %s: out of the tunnel, blender control2 %#x and keyer %#x are not as the VBIOS left them",
	      l->name, what, fake_regs[r.dc->hwseq->regs->BLND_CONTROL2[0]],
	      fake_regs[TO_DCE_TRANSFORM(r.xfm)->regs->LB_KEYER_COLOR_CTRL]);
	/* out of the tunnel the pipe no longer holds the stages it sets: a read back says so */
	{
		struct dc_byte_tunnel_readback rb;
		char why[512];

		dc_stream_read_byte_tunnel(r.dc, r.pipe.stream, &rb);
		CHECK(rb.input == DC_BYTE_TUNNEL_INPUT_NONE && r.ipp->byte_passthrough_input == DC_BYTE_TUNNEL_INPUT_NONE,
		      "%s, %s: out of the tunnel the read back says input path %u", l->name, what, rb.input);
		CHECK(!rb.blnd_read && !rb.lb_keyer_read && amdgpu_dm_dvbridge_dce_stages_why(&rb, why, sizeof(why)) &&
		      strstr(why, "not every stage"),
		      "%s, %s: out of the tunnel the read back still says the tunnel holds the blender (%d) or keyer (%d)",
		      l->name, what, rb.blnd_read, rb.lb_keyer_read);
	}
}

/*
 * the registers of the stream encoder that hold a generic packet, which keep the last one written,
 * and the bit with which DC asks for packet 0 to be taken at the next frame (AFMT_GENERIC0_UPDATE,
 * written with every update of that packet where AFMT_VBI_PACKET_CONTROL1 is not listed: DCE 11.2
 * and 12; a trigger on the hardware, a bit that stays in the fake register file)
 */
static bool generic_packet_register(const struct rig *r, uint32_t addr, uint32_t a, uint32_t b)
{
	const struct dce110_stream_encoder *enc = DCE110STRENC_FROM_STRENC(r->se);
	const struct dce110_stream_enc_registers *e = enc->regs;
	const uint32_t *g = &e->AFMT_GENERIC_0;
	int i;

	for (i = 0; i < 8; i++)
		if (addr == g[i])
			return true;
	if (addr == e->AFMT_VBI_PACKET_CONTROL)
		return ((a ^ b) & ~enc->se_mask->AFMT_GENERIC0_UPDATE) == 0;
	return addr == e->AFMT_GENERIC_HDR;
}

/*
 * Straight from the desktop into the tunnel and back to the desktop, as a user goes from the menus
 * to a Dolby Vision video and back: the tunnel takes the input path whatever the desktop left there
 * (the legacy input gamma LUT of lut_scaled among it), and the desktop is programmed as it was. The
 * only registers allowed to differ are those of a generic packet (generic_packet_register()): the
 * Dolby VSIF stays in them, with the packet no longer sent, as after any vendor InfoFrame.
 */
static void direct_sequence(const struct layout *l, const struct scen *desk, bool bits_in, bool bits_out)
{
	static uint32_t img_desk[FAKE_REGS], img_back[FAKE_REGS];
	uint32_t diff[64];
	char what[160];
	struct rig r;
	int nd, i;
	uint32_t csc;

	snprintf(what, sizeof(what), "straight from \"%s\" and back, update bits %s in and %s out", desk->name,
		 bits_in ? "full" : "none", bits_out ? "full" : "none");
	rig_make(&r, l);
	fake_reset();
	csc = TO_DCE_IPP(r.ipp)->regs->INPUT_CSC_CONTROL;
	fake_regs[csc] = 2;
	vbios_presets(&r);
	rig_build(&r, desk, true);
	rig_program(&r);
	snapshot(img_desk);

	rig_build(&r, &tunnel_4k, bits_in);
	rig_program(&r);
	check_tunnel_image(&r, what);
	check_infoframes(&r, what);

	rig_build(&r, desk, bits_out);
	rig_program(&r);
	snapshot(img_back);
	nd = image_diff(img_desk, img_back, diff, ARRAY_SIZE(diff));
	for (i = 0; i < nd && i < (int)ARRAY_SIZE(diff); i++)
		CHECK(generic_packet_register(&r, diff[i], img_desk[diff[i]], img_back[diff[i]]) ||
		      (t_input == DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY && lut_register(&r, diff[i])),
		      "%s, %s: register %#x is %#x back on the desktop, %#x before the tunnel", l->name, what, diff[i],
		      img_back[diff[i]], img_desk[diff[i]]);
	CHECK(fake_regs[csc] == 2, "%s, %s: the graphics input CSC is in mode %u back on the desktop, not 2",
	      l->name, what, fake_regs[csc] & 3);
	CHECK(SEF(&r, HDMI_GENERIC_PACKET_CONTROL0, HDMI_GENERIC0_SEND) == 0,
	      "%s, %s: the Dolby VSIF is still sent on the desktop", l->name, what);
}

/*
 * A suspend with the tunnel on: the registers come back as the hardware and the VBIOS set them (the
 * graphics input CSC as the VBIOS leaves it), while the blocks keep what they last programmed. The
 * first programming after it, without update bits, puts the tunnel back; out of the tunnel the pipe
 * is as before it.
 */
static void suspend_sequence(const struct layout *l)
{
	static uint32_t img_off[FAKE_REGS];
	uint32_t diff[64];
	const char *what = "after a suspend, without update bits";
	struct rig r;
	uint32_t csc;
	int nd, i;

	rig_make(&r, l);
	fake_reset();
	csc = TO_DCE_IPP(r.ipp)->regs->INPUT_CSC_CONTROL;
	fake_regs[csc] = 2;
	vbios_presets(&r);
	rig_build(&r, &like_tunnel, true);
	rig_program(&r);
	snapshot(img_off);
	rig_build(&r, &tunnel_4k, true);
	rig_program(&r);
	check_tunnel_image(&r, "before a suspend");

	fake_reset();
	fake_regs[csc] = 2;
	vbios_presets(&r);
	rig_build(&r, &tunnel_4k, false);
	rig_program(&r);
	check_tunnel_image(&r, what);
	check_infoframes(&r, what);

	rig_build(&r, &like_tunnel, false);
	rig_program(&r);
	nd = image_diff(img_off, fake_regs, diff, ARRAY_SIZE(diff));
	for (i = 0; i < nd && i < (int)ARRAY_SIZE(diff); i++)
		CHECK(t_input == DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY && lut_register(&r, diff[i]),
		      "%s, %s: out of the tunnel, register %#x differs from before it (%#x, before %#x)",
		      l->name, what, diff[i], fake_regs[diff[i]], img_off[diff[i]]);
	CHECK(fake_regs[csc] == 2, "%s, %s: the graphics input CSC is in mode %u out of the tunnel, not 2",
	      l->name, what, fake_regs[csc] & 3);
}

/*
 * linux-9889: the CRC of a byte tunnel stream is the formatter's. dc_stream_configure_crc() turns it on
 * (every bit of each component in its signature) and off; dc_stream_get_crc() gives its signatures, not
 * the CRTC's; a stream without the tunnel, or a tunnel with the parameter off, leaves the formatter's
 * CRC alone; a stream that replaces the tunnel with the CRC on turns it off.
 */
static void check_fmt_crc(const struct layout *l)
{
	struct rig r;
	struct dce110_opp *o;
	uint32_t cntl, rg, b, cr, cg, cb, keep;
	unsigned long writes;
	const char *n = l->name;

	rig_make(&r, l);
	fake_reset();
	o = TO_DCE110_OPP(r.opp);
	CHECK(o->regs->FMT_CRC_CNTL && o->regs->FMT_CRC_SIG_RED_GREEN && o->regs->FMT_CRC_SIG_BLUE_CONTROL &&
	      o->regs->FMT_CRC_SIG_RED_GREEN_MASK && o->regs->FMT_CRC_SIG_BLUE_CONTROL_MASK,
	      "%s: the formatter's CRC is not listed", n);
	keep = 0x50;	/* a value of FMT_CRC_CNTL that DC never writes, as a VBIOS might leave it */
	fake_regs[o->regs->FMT_CRC_CNTL] = keep;

	/* a stream without the tunnel: the formatter's CRC is not touched */
	rig_build(&r, &like_tunnel, true);
	dc_stream_configure_crc(r.dc, r.pipe.stream, NULL, true, true, 0, true, CRC_POLY_MODE_16);
	dc_stream_configure_crc(r.dc, r.pipe.stream, NULL, false, false, 0, true, CRC_POLY_MODE_16);
	CHECK(fake_regs[o->regs->FMT_CRC_CNTL] == keep && !o->fmt_crc_on,
	      "%s: a stream without the tunnel changed the formatter's CRC (%#x)", n, fake_regs[o->regs->FMT_CRC_CNTL]);
	CHECK(!dc_stream_read_fmt_crc(r.dc, r.pipe.stream, &cntl, &rg, &b),
	      "%s: a stream without the tunnel says its CRC is the formatter's", n);

	/* the tunnel: on, continuous, every bit, its signatures (from a value without CONT_EN) */
	keep = 0x40;
	fake_regs[o->regs->FMT_CRC_CNTL] = keep;
	rig_build(&r, &tunnel_4k, true);
	dc_stream_configure_crc(r.dc, r.pipe.stream, NULL, true, true, 0, true, CRC_POLY_MODE_16);
	CHECK(OPPF(&r, FMT_CRC_CNTL, FMT_CRC_EN) == 1 && OPPF(&r, FMT_CRC_CNTL, FMT_CRC_CONT_EN) == 1,
	      "%s: the formatter's CRC is not on, continuous (%#x)", n, fake_regs[o->regs->FMT_CRC_CNTL]);
	CHECK((fake_regs[o->regs->FMT_CRC_CNTL] & ~(o->opp_mask->FMT_CRC_EN | o->opp_mask->FMT_CRC_CONT_EN)) ==
	      (keep & ~(o->opp_mask->FMT_CRC_EN | o->opp_mask->FMT_CRC_CONT_EN)),
	      "%s: the rest of FMT_CRC_CNTL changed (%#x)", n, fake_regs[o->regs->FMT_CRC_CNTL]);
	CHECK(OPPF(&r, FMT_CRC_SIG_RED_GREEN_MASK, FMT_CRC_SIG_RED_MASK) == 0xffff &&
	      OPPF(&r, FMT_CRC_SIG_RED_GREEN_MASK, FMT_CRC_SIG_GREEN_MASK) == 0xffff &&
	      OPPF(&r, FMT_CRC_SIG_BLUE_CONTROL_MASK, FMT_CRC_SIG_BLUE_MASK) == 0xffff,
	      "%s: the signatures do not take every bit (%#x %#x)", n,
	      fake_regs[o->regs->FMT_CRC_SIG_RED_GREEN_MASK], fake_regs[o->regs->FMT_CRC_SIG_BLUE_CONTROL_MASK]);
	CHECK(dc_stream_read_fmt_crc(r.dc, r.pipe.stream, &cntl, &rg, &b) &&
	      cntl == fake_regs[o->regs->FMT_CRC_CNTL] && rg == 0xffffffffu && (b & 0xffff) == 0xffff,
	      "%s: the read back of the formatter's CRC (%#x %#x %#x)", n, cntl, rg, b);
	fake_regs[o->regs->FMT_CRC_SIG_RED_GREEN] = 0x22221111;
	fake_regs[o->regs->FMT_CRC_SIG_BLUE_CONTROL] = 0x99993333;
	cr = cg = cb = 0;
	CHECK(dc_stream_get_crc(r.dc, r.pipe.stream, 0, &cr, &cg, &cb) && cr == 0x1111 && cg == 0x2222 && cb == 0x3333,
	      "%s: the CRC of the tunnel is not the formatter's (%#x %#x %#x)", n, cr, cg, cb);

	/* the parameter off: the CRTC's, even with the formatter's still on, and the formatter's off */
	r.pipe.stream->byte_tunnel_crc_fmt = false;
	r.dc->current_state->res_ctx.pipe_ctx[0].stream = r.pipe.stream;
	cr = cg = cb = 0x5555;
	dc_stream_get_crc(r.dc, r.pipe.stream, 0, &cr, &cg, &cb);
	CHECK(!(cr == 0x1111 && cg == 0x2222 && cb == 0x3333),
	      "%s: a stream without the formatter's CRC still gets it", n);
	dc_stream_configure_crc(r.dc, r.pipe.stream, NULL, true, true, 0, true, CRC_POLY_MODE_16);
	CHECK(OPPF(&r, FMT_CRC_CNTL, FMT_CRC_EN) == 0 && !o->fmt_crc_on,
	      "%s: amdgpu.dvbridge_dce_crc=0 leaves the formatter's CRC on", n);
	cr = cg = cb = 0x5555;
	dc_stream_get_crc(r.dc, r.pipe.stream, 0, &cr, &cg, &cb);
	CHECK(!(cr == 0x1111 && cg == 0x2222 && cb == 0x3333),
	      "%s: amdgpu.dvbridge_dce_crc=0 still gives the formatter's CRC", n);
	r.pipe.stream->byte_tunnel_crc_fmt = true;

	/* on again, then a stream without the tunnel replaces it with the CRC on: off */
	dc_stream_configure_crc(r.dc, r.pipe.stream, NULL, true, true, 0, true, CRC_POLY_MODE_16);
	CHECK(o->fmt_crc_on, "%s: the formatter's CRC does not come on again", n);
	rig_build(&r, &like_tunnel, true);
	dc_stream_configure_crc(r.dc, r.pipe.stream, NULL, true, true, 0, true, CRC_POLY_MODE_16);
	CHECK(OPPF(&r, FMT_CRC_CNTL, FMT_CRC_EN) == 0 && !o->fmt_crc_on,
	      "%s: the formatter's CRC stays on for a stream without the tunnel", n);
	/* and with the CRC off, nothing more is written there */
	writes = fake_writes;
	keep = fake_regs[o->regs->FMT_CRC_CNTL];
	dc_stream_configure_crc(r.dc, r.pipe.stream, NULL, false, false, 0, true, CRC_POLY_MODE_16);
	CHECK(fake_regs[o->regs->FMT_CRC_CNTL] == keep, "%s: the formatter's CRC written after it was off", n);
	(void)writes;

	/* the tunnel turns it off with the CRC */
	rig_build(&r, &tunnel_4k, true);
	dc_stream_configure_crc(r.dc, r.pipe.stream, NULL, true, true, 0, true, CRC_POLY_MODE_16);
	dc_stream_configure_crc(r.dc, r.pipe.stream, NULL, false, false, 0, true, CRC_POLY_MODE_16);
	CHECK(OPPF(&r, FMT_CRC_CNTL, FMT_CRC_EN) == 0 && OPPF(&r, FMT_CRC_CNTL, FMT_CRC_CONT_EN) == 0 &&
	      !o->fmt_crc_on, "%s: the formatter's CRC stays on after the CRC ends", n);
	cr = 0;
	CHECK(!dc_stream_get_crc(r.dc, r.pipe.stream, 0, &cr, &cg, &cb) || cr != 0x1111,
	      "%s: a CRC is given from the formatter while its CRC is off", n);
}

/*
 * Hades (linux-9281): a tunnel stream without an input path (amdgpu.dvbridge_dce_input=none, which amdgpu_dm
 * refuses before DC sees it): dce_ipp_set_byte_passthrough() takes nothing, and the input path is
 * programmed as for the same stream without the tunnel (prescale 0x2020, the LUT in bypass, the input
 * CSC as the VBIOS left it); the read back says so.
 */
static void check_no_input(const struct layout *l)
{
	enum dc_byte_tunnel_input keep_input = t_input;
	struct dc_byte_tunnel_readback rb;
	struct rig r;
	uint32_t csc;
	char why[384];

	rig_make(&r, l);
	fake_reset();
	csc = TO_DCE_IPP(r.ipp)->regs->INPUT_CSC_CONTROL;
	fake_regs[csc] = 2;
	vbios_presets(&r);
	t_input = DC_BYTE_TUNNEL_INPUT_NONE;
	rig_build(&r, &tunnel_4k, true);
	rig_program(&r);
	t_input = keep_input;
	CHECK(!r.ipp->byte_passthrough, "%s, no input path: the IPP says it is in passthrough", l->name);
	CHECK(IPPF(&r, PRESCALE_GRPH_CONTROL, GRPH_PRESCALE_BYPASS) == 0 &&
	      IPPF(&r, PRESCALE_VALUES_GRPH_R, GRPH_PRESCALE_SCALE_R) == 0x2020 &&
	      IPPF(&r, INPUT_GAMMA_CONTROL, GRPH_INPUT_GAMMA_MODE) == 1 && fake_regs[csc] == 2,
	      "%s, no input path: the input path not as without the tunnel (scale %#x, CSC %u)", l->name,
	      IPPF(&r, PRESCALE_VALUES_GRPH_R, GRPH_PRESCALE_SCALE_R), fake_regs[csc] & 3);
	CHECK(dc_stream_read_byte_tunnel(r.dc, r.pipe.stream, &rb) && rb.input == DC_BYTE_TUNNEL_INPUT_NONE &&
	      amdgpu_dm_dvbridge_dce_readback_why(&rb, why, sizeof(why)) && strstr(why, "input path none, none asked for"),
	      "%s, no input path: the read back does not say so (%u, %s)", l->name, rb.input, why);
}

/*
 * Hades (linux-9905 and 9934): who offers the tunnel. DCE 11.2 (Polaris), 11.22, 12.0 and 12.1 (Vega M, Vega) by
 * themselves; a choice, on or off, goes first on each; no other display core of DCE does, not even where a person asked;
 * and the parameter reads what holds.
 */
/*
 * linux-9906 (issue 79): the tunnel at the timing of the desktop, both ways. DC keeps the pipe then
 * (pipe_need_reprogram(), dc_resource.c): dce110_apply_single_controller_ctx_to_hw() does not run, and what
 * reaches the registers is the update of the plane (the front end, the blender) and that of the stream
 * (dither_option: opp_program_fmt(); the InfoFrames), as amdgpu_dm sends them. no_expansion: as
 * amdgpu.dvbridge_dce_expansion=0, the default, asks.
 */
static void kept_program(struct rig *r)
{
	struct dc_stream_state *st = r->pipe.stream;

	t_program_front_end_for_pipe(r->dc, &r->pipe);
	t_program_surface_visibility(r->dc, &r->pipe);
	r->opp->funcs->opp_program_fmt(r->opp, &st->bit_depth_params, &st->clamping);
	r->se->funcs->update_hdmi_info_packets(r->se, &r->pipe.stream_res.encoder_info_frame);
}

/* ... and a pipe set up whole: the same, and what dce110_apply_single_controller_ctx_to_hw() sets */
static void whole_program(struct rig *r)
{
	t_set_stream_dyn_expansion(r->opp, r->pipe.stream);
	kept_program(r);
}

static void kept_build(struct rig *r, const struct scen *s, bool no_expansion, bool full_update)
{
	rig_build(r, s, full_update);
	/* (as amdgpu_dm_dvbridge_fill_stream(): set on the tunnel's streams only) */
	r->pipe.stream->byte_tunnel_no_expansion = s->tunnel && no_expansion;
}

static void kept_sequence(const struct layout *l, bool no_expansion, bool tunnel_whole)
{
	static uint32_t img_desk[FAKE_REGS];
	const uint32_t want = no_expansion ? 0 : 1;
	struct dc_byte_tunnel_readback rb;
	struct pipe_ctx before;
	uint32_t diff[64];
	char what[160], why[512];
	struct rig r;
	int nd, i;

	snprintf(what, sizeof(what), "the tunnel %s at the timing of the desktop, the expansion asked %s",
		 tunnel_whole ? "set up whole" : "taking over the pipe", no_expansion ? "off" : "on");
	rig_make(&r, l);
	fake_reset();
	fake_regs[TO_DCE_IPP(r.ipp)->regs->INPUT_CSC_CONTROL] = 2;
	vbios_presets(&r);
	fake_watch_addr = TO_DCE110_OPP(r.opp)->regs->FMT_DYNAMIC_EXP_CNTL;
	kept_build(&r, &desktop_4k, no_expansion, true);
	whole_program(&r);
	snapshot(img_desk);
	CHECK(OPPF(&r, FMT_DYNAMIC_EXP_CNTL, FMT_DYNAMIC_EXP_EN) == 1, "%s, %s: the desktop is not expanded", l->name, what);
	fake_watch_n = 0;
	kept_build(&r, &desktop_4k, no_expansion, false);
	kept_program(&r);
	CHECK(fake_watch_n == 0, "%s, %s: a frame of the desktop writes the expansion", l->name, what);
	before = r.pipe;

	kept_build(&r, &tunnel_4k, no_expansion, false);
	r.link->link_state_valid = true;
	CHECK(!pipe_need_reprogram(&before, &r.pipe), "%s, %s: DC does not keep the pipe", l->name, what);
	if (tunnel_whole)
		whole_program(&r);
	else
		kept_program(&r);
	CHECK(OPPF(&r, FMT_DYNAMIC_EXP_CNTL, FMT_DYNAMIC_EXP_EN) == want, "%s, %s: the expansion of the tunnel is %u, not %u",
	      l->name, what, OPPF(&r, FMT_DYNAMIC_EXP_CNTL, FMT_DYNAMIC_EXP_EN), want);
	CHECK(OPPF(&r, FMT_BIT_DEPTH_CONTROL, FMT_TRUNCATE_EN) == 1 && OPPF(&r, FMT_BIT_DEPTH_CONTROL, FMT_TRUNCATE_DEPTH) == 1 &&
	      OPPF(&r, FMT_BIT_DEPTH_CONTROL, FMT_SPATIAL_DITHER_EN) == 0 &&
	      OPPF(&r, FMT_BIT_DEPTH_CONTROL, FMT_TEMPORAL_DITHER_EN) == 0 &&
	      OPPF(&r, FMT_CLAMP_CNTL, FMT_CLAMP_DATA_EN) == 0 && OPPF(&r, FMT_CONTROL, FMT_PIXEL_ENCODING) == 0,
	      "%s, %s: the truncation, the clamp or the encoding is not the tunnel's", l->name, what);
	check_infoframes(&r, what);
	dc_stream_read_byte_tunnel(r.dc, r.pipe.stream, &rb);
	CHECK(!amdgpu_dm_dvbridge_dce_readback_why(&rb, why, sizeof(why)), "%s, %s: refused after its read back (%s)",
	      l->name, what, why);
	/* the frames of the video */
	fake_watch_n = 0;
	for (i = 0; i < 3; i++) {
		kept_build(&r, &tunnel_4k, no_expansion, false);
		kept_program(&r);
	}
	CHECK(fake_watch_n == 0, "%s, %s: %u writes of the expansion in three frames of the tunnel", l->name, what, fake_watch_n);

	/* and back to the desktop in the same mode */
	kept_build(&r, &desktop_4k, no_expansion, false);
	kept_program(&r);
	nd = image_diff(img_desk, fake_regs, diff, ARRAY_SIZE(diff));
	for (i = 0; i < nd && i < (int)ARRAY_SIZE(diff); i++)
		CHECK(generic_packet_register(&r, diff[i], img_desk[diff[i]], fake_regs[diff[i]]) ||
		      (t_input == DC_BYTE_TUNNEL_INPUT_LUT_IDENTITY && lut_register(&r, diff[i])),
		      "%s, %s: register %#x is %#x back on the desktop, %#x before the tunnel", l->name, what, diff[i],
		      fake_regs[diff[i]], img_desk[diff[i]]);
	fake_watch_n = 0;
	kept_build(&r, &desktop_4k, no_expansion, false);
	kept_program(&r);
	CHECK(fake_watch_n == 0, "%s, %s: a frame of the desktop after the tunnel writes the expansion", l->name, what);
	fake_watch_addr = 0;
}

/*
 * linux-9907: what a bad read back refuses. Of a pipe that DC kept: the frames of that tunnel, and no longer the next
 * tunnel, whose output is set up whole (the link not valid: pipe_need_reprogram()); of one set up whole: every commit
 * of the tunnel, for good. A commit without the tunnel is never refused.
 */
void *t_readback_make(void);
bool t_readback_refuses(void *driver, struct dc_stream_state *before, struct dc_stream_state *after);
void t_readback_commits(void *driver);
const char *t_readback_bad(void *driver);

static void check_readback_verdict(const struct layout *l)
{
	struct dc_stream_state *desk, *video, *other;
	struct pipe_ctx p_desk, p_video;
	void *driver;
	struct rig r;
	int i;

	rig_make(&r, l);
	rig_build(&r, &desktop_4k, true);
	desk = r.pipe.stream;
	p_desk = r.pipe;
	rig_build(&r, &tunnel_4k, true);
	video = r.pipe.stream;
	p_video = r.pipe;
	rig_build(&r, &limited_1080, true);
	other = r.pipe.stream;
#define TURN(before, after, refused, whole, label) do { \
	r.link->link_state_valid = true; \
	CHECK(t_readback_refuses(driver, before, after) == (refused), "%s, read back, %s: %s", l->name, label, \
	      (refused) ? "not refused" : "refused"); \
	if (!(refused)) { \
		t_readback_commits(driver); \
		CHECK(r.link->link_state_valid == !(whole), "%s, read back, %s: the output is %sset up whole", l->name, label, \
		      (whole) ? "not " : ""); \
	} } while (0)

	/* nothing bad: every tunnel takes over the pipe */
	driver = t_readback_make();
	for (i = 0; i < 2; i++) {
		TURN(desk, video, false, false, "a tunnel over the timing of the desktop");
		CHECK(!pipe_need_reprogram(&p_desk, &p_video), "%s, read back: DC does not keep the pipe", l->name);
		TURN(video, video, false, false, "a frame of it");
		TURN(video, desk, false, false, "its end");
	}
	/* bad, of a pipe that was kept */
	TURN(desk, video, false, false, "the tunnel whose read back is bad");
	CHECK(strstr(t_readback_bad(driver), "kept"), "%s, read back: a kept pipe is not said to be one", l->name);
	/* (both lines of the DCE log can say that it was bad) */
	CHECK(strstr(t_readback_bad(driver), "kept"), "%s, read back: the second line of the log gives the tunnel up", l->name);
	TURN(video, video, true, false, "a frame of the tunnel after a bad read back");
	TURN(video, desk, false, false, "the way out of it");
	TURN(desk, desk, false, false, "a frame of the desktop after it");
	for (i = 0; i < 2; i++) {
		TURN(desk, video, false, true, "the next tunnel");
		CHECK(pipe_need_reprogram(&p_desk, &p_video), "%s, read back: DC keeps the pipe of a link that is not valid", l->name);
		TURN(video, video, false, false, "a frame of the next tunnel");
		TURN(video, desk, false, false, "the end of the next tunnel");
	}
	/* bad again, set up whole: for good */
	TURN(desk, video, false, true, "the tunnel whose whole set up is bad");
	CHECK(strstr(t_readback_bad(driver), "loaded again"), "%s, read back: a bad whole set up is not the last word", l->name);
	TURN(video, video, true, false, "a frame after the last word");
	TURN(video, desk, false, false, "the way out after the last word");
	TURN(desk, video, true, false, "a tunnel after the last word");
	TURN(NULL, video, true, false, "a tunnel from an output that was off after the last word");
	/* bad at once, in another mode than the one before it, or from an output that was off: DC kept nothing */
	for (i = 0; i < 2; i++) {
		driver = t_readback_make();
		TURN(i ? NULL : other, video, false, false, "a tunnel that changes the mode");
		CHECK(strstr(t_readback_bad(driver), "loaded again"), "%s, read back: a mode set up whole is said to be kept", l->name);
		TURN(video, video, true, false, "a frame of a tunnel that changed the mode");
		TURN(video, desk, false, false, "the way out of it");
		TURN(desk, video, true, false, "the next tunnel after a mode set up whole");
	}
#undef TURN
}

int t_dce_offer(struct dc *dc, const char *val, bool *offered, bool *by_itself, char *reads);

static void check_offer(void)
{
	static const struct {
		enum dce_version version;
		bool own;
	} cores[] = { { DCE_VERSION_11_2, true }, { DCE_VERSION_11_22, true }, { DCE_VERSION_12_0, true },
		      { DCE_VERSION_12_1, true }, { DCE_VERSION_11_0, false } /* not reviewed */ };
	/* what a kernel line can say, and what comes of it: 0 as the core has it, 1 on, 2 off */
	static const struct {
		const char *val;
		int is;
		bool refused;
	} lines[] = { { "-", 0 }, { "0", 0 }, { "0\n", 0 }, { "1", 1 }, { "y", 1 }, { "Y", 1 }, { "on", 1 }, { NULL, 1 },
		      { "n", 2 }, { "N", 2 }, { "off", 2 }, { "2", 0, true }, { "x", 0, true }, { "", 0, true } };
	struct dc_context ctx = { 0 };
	struct dc *dc = calloc(1, sizeof(*dc));
	size_t i, j;

	dc->ctx = &ctx;
	for (i = 0; i < ARRAY_SIZE(cores); i++) {
		for (j = 0; j < ARRAY_SIZE(lines); j++) {
			const char *val = lines[j].val ? lines[j].val : "(the name alone)";
			const bool want = lines[j].is == 1 || (lines[j].is == 0 && cores[i].own);
			bool offered, own;
			char reads;
			int ret;

			ctx.dce_version = cores[i].version;
			ret = t_dce_offer(dc, lines[j].val, &offered, &own, &reads);
			CHECK(offered == (want && cores[i].own), "core %d, amdgpu.dvbridge_dce=%s: the tunnel is %soffered", cores[i].version, val,
			      offered ? "" : "not ");
			CHECK(own == cores[i].own, "core %d: by itself it is %s", cores[i].version, own ? "on" : "off");
			CHECK(reads == (want ? 'Y' : 'N'), "core %d, amdgpu.dvbridge_dce=%s: reads %c", cores[i].version, val, reads);
			CHECK(!ret == !lines[j].refused, "amdgpu.dvbridge_dce=%s: %d", val, ret);
		}
	}
	/* a DCN does not look at it, and reads N where nobody asked */
	for (j = 0; j < 4; j++) {
		static const char *const val[] = { "-", "0", "n", "1" };
		bool offered, own;
		char reads;

		ctx.dce_version = DCN_VERSION_3_0;
		t_dce_offer(dc, val[j], &offered, &own, &reads);
		CHECK(offered && !own, "DCN 3.0, amdgpu.dvbridge_dce=%s: offered %d, by itself %d", val[j], offered, own);
		CHECK(reads == (j == 3 ? 'Y' : 'N'), "DCN 3.0, amdgpu.dvbridge_dce=%s: reads %c", val[j], reads);
	}
	free(dc);
}

/* DCN keeps its line buffer at 36 bpp with the flag set: the DCE branch is the only one that reads it. */
static void check_dcn_untouched(void)
{
	struct rig r;

	rig_make(&r, &layouts[0]);
	fake_reset();
	r.ctx.dce_version = DCN_VERSION_3_0;
	rig_build(&r, &tunnel_4k, true);
	CHECK(r.pipe.plane_res.scl_data.lb_params.depth == LB_PIXEL_DEPTH_36BPP,
	      "DCN 3.0: a byte tunnel stream changes the line buffer depth (%d)", r.pipe.plane_res.scl_data.lb_params.depth);
	/* and the 1080p tunnel takes the same line buffer on DCE */
	rig_make(&r, &layouts[2]);
	fake_reset();
	rig_build(&r, &tunnel_1080, true);
	CHECK(r.pipe.plane_res.scl_data.lb_params.depth == LB_PIXEL_DEPTH_24BPP &&
	      r.pipe.plane_res.scl_data.taps.v_taps == 1, "DCE 12.0, 1080p: line buffer %d, %u taps",
	      r.pipe.plane_res.scl_data.lb_params.depth, r.pipe.plane_res.scl_data.taps.v_taps);
}

static int run_tunnel(void)
{
	static const struct scen *const befores[] = { &desktop_4k, &lut_8bit, &lut_scaled };
	unsigned int li, bi;
	int in, out;

	/* Hades (linux-9281): each input path in turn, as the check of the output tries them */
	for (t_input = DC_BYTE_TUNNEL_INPUT_PRESCALE_UNITY; t_input < DC_BYTE_TUNNEL_INPUT_NONE; t_input++) {
		for (li = 0; li < ARRAY_SIZE(layouts); li++)
			for (bi = 0; bi < ARRAY_SIZE(befores); bi++)
				for (in = 0; in < 2; in++)
					for (out = 0; out < 2; out++) {
						tunnel_sequence(&layouts[li], befores[bi], in, out);
						direct_sequence(&layouts[li], befores[bi], in, out);
					}
		for (li = 0; li < ARRAY_SIZE(layouts); li++)
			suspend_sequence(&layouts[li]);
		for (li = 0; li < ARRAY_SIZE(layouts); li++)
			for (in = 0; in < 2; in++)
				for (out = 0; out < 2; out++)
					kept_sequence(&layouts[li], in, out);
		printf("tunnel, input path %s: %d checks so far, %d failures\n", t_input_name[t_input], checks, failures);
	}
	t_input = DC_BYTE_TUNNEL_INPUT_PRESCALE_UNITY;
	for (li = 0; li < ARRAY_SIZE(layouts); li++)
		check_no_input(&layouts[li]);
	for (li = 0; li < ARRAY_SIZE(layouts); li++)
		check_fmt_crc(&layouts[li]);
	for (li = 0; li < ARRAY_SIZE(layouts); li++)
		check_readback_verdict(&layouts[li]);
	check_offer();
	check_dcn_untouched();
	CHECK(fake_out_of_range == 0, "%lu register accesses out of range", fake_out_of_range);
	CHECK(shim_warnings == 0, "%d warnings of the display core (WARN_ON/ASSERT/BREAK_TO_DEBUGGER)", shim_warnings);
	printf("tunnel: %d checks, %d failures\n", checks, failures);
	return failures ? 1 : 0;
}
#endif

int main(int argc, char **argv)
{
	if (argc == 3 && !strcmp(argv[1], "normal"))
		return run_normal(argv[2]);
#ifdef HADES_NEW
	if (argc == 2 && !strcmp(argv[1], "tunnel"))
		return run_tunnel();
#endif
	fprintf(stderr, "usage: %s normal <log> | tunnel\n", argv[0]);
	return 2;
}
