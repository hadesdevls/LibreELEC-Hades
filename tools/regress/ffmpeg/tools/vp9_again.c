/* SPDX-License-Identifier: GPL-2.0-or-later
 * Copyright (C) 2026 LibreELEC Hades
 *
 * vp9_again <file with VP9 and HDR10+> <threads>: its first picture, coded once and shown many times by packets that
 * only say so (show_existing_frame), each with the HDR10+ metadata of its time, but some. What comes out must have the
 * metadata of its own packet, once, or keep those that it had (ffmpeg-9954). Prints "VP9-AGAIN PASSED|FAILED: ...".
 */
#include <libavcodec/avcodec.h>
#include <libavformat/avformat.h>
#include <libavutil/hdr_dynamic_metadata.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define SHOWN 24
#define KEY 7777
static int checks, failed;
static void check(int ok, const char *what, int n, int got)
{
	++checks;
	if (!ok) {
		++failed;
		printf("FAIL: %s, picture %d: %d\n", what, n, got);
	}
}
static int value(int n) { return n == 0 ? KEY : n % 5 == 4 ? KEY : 1000 + n; }

int main(int argc, char **argv)
{
	AVFormatContext *in = NULL;
	AVPacket *key = av_packet_alloc(), *again = av_packet_alloc();
	AVFrame *frame = av_frame_alloc();
	AVCodecContext *c;
	size_t size = 0;
	uint8_t *of;
	int out = 0;

	if (argc != 3 || avformat_open_input(&in, argv[1], NULL, NULL) < 0 || av_read_frame(in, key) < 0)
		return 2;
	of = av_packet_get_side_data(key, AV_PKT_DATA_DYNAMIC_HDR10_PLUS, &size);
	if (in->streams[0]->codecpar->codec_id != AV_CODEC_ID_VP9 || !(key->flags & AV_PKT_FLAG_KEY) ||
	    !of || size < sizeof(AVDynamicHDRPlus))
		return 2;
	((AVDynamicHDRPlus *)of)->params[0].average_maxrgb = av_make_q(KEY, 100000);
	c = avcodec_alloc_context3(avcodec_find_decoder(AV_CODEC_ID_VP9));
	avcodec_parameters_to_context(c, in->streams[0]->codecpar);
	c->thread_count = atoi(argv[2]);
	if (avcodec_open2(c, NULL, NULL) < 0)
		return 2;
	for (int n = 0; n <= SHOWN + 1; ++n) {
		if (n == 0) {
			avcodec_send_packet(c, key);
		} else if (n <= SHOWN) {
			/* frame marker 2, the profile with its low bit first, show_existing_frame, which of the 8 */
			const int profile = c->profile;
			av_new_packet(again, 1);
			again->data[0] = 2 << 6 | (profile & 1) << 5 | (profile >> 1 & 1) << 4 | 1 << 3 | n % 8;
			again->pts = again->dts = 1000 * n;
			if (value(n) != KEY) {
				uint8_t *own = av_packet_new_side_data(again, AV_PKT_DATA_DYNAMIC_HDR10_PLUS, size);
				memcpy(own, of, size);
				((AVDynamicHDRPlus *)own)->params[0].average_maxrgb = av_make_q(value(n), 100000);
			}
			avcodec_send_packet(c, again);
			av_packet_unref(again);
		} else {
			avcodec_send_packet(c, NULL);
		}
		while (avcodec_receive_frame(c, frame) >= 0) {
			int of_it = 0, got = 0;
			for (int i = 0; i < frame->nb_side_data; ++i)
				if (frame->side_data[i]->type == AV_FRAME_DATA_DYNAMIC_HDR_PLUS) {
					++of_it;
					got = ((AVDynamicHDRPlus *)frame->side_data[i]->data)->params[0].average_maxrgb.num;
				}
			check(of_it == 1, "one description", out, of_it);
			check(got == value(out), "that of its time", out, got);
			check(out == 0 || frame->pts == 1000 * out, "in its place", out, (int)frame->pts);
			av_frame_unref(frame);
			++out;
		}
	}
	check(out == SHOWN + 1, "all of them", out, out);
	printf("VP9-AGAIN %s: %d checks, %d failed\n", failed ? "FAILED" : "PASSED", checks, failed);
	avcodec_free_context(&c);
	av_packet_free(&key);
	av_packet_free(&again);
	av_frame_free(&frame);
	avformat_close_input(&in);
	return failed != 0;
}
