/* pb_video.c v1 (VID1): pb_video.h on FFmpeg's libavcodec, built with the Indeo 5 decoder only (build-ffmpeg.sh). */
#define PB_VIDEO_BUILD
#include "pb_video.h"

#include <libavcodec/avcodec.h>
#include <libavutil/avutil.h>
#include <libavutil/log.h>

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct {
	AVCodecContext *ctx;
	AVFrame *frame;
	AVPacket *packet;
	int w, h;
} decoder;

int pb_video_abi(void) { return PB_VIDEO_ABI; }
const char *pb_video_info(void)
{
	static char t[160];
	snprintf(t, sizeof t, "FFmpeg %s (%s), Indeo 5 decoder only, %s", av_version_info(), LIBAVCODEC_IDENT, avcodec_license());
	return t;
}

void pb_video_close(void *p)
{
	decoder *d = (decoder *)p;
	if (!d) return;
	avcodec_free_context(&d->ctx);
	av_frame_free(&d->frame);
	av_packet_free(&d->packet);
	free(d);
}

void *pb_video_open(uint32_t fourcc, int w, int h)
{
	uint32_t f = fourcc | 0x20202020u;   /* lower case */
	if (f != ('i' | 'v' << 8 | '5' << 16 | (uint32_t)'0' << 24) || w < 1 || h < 1 || w > 4096 || h > 4096) return NULL;
	const AVCodec *codec = avcodec_find_decoder(AV_CODEC_ID_INDEO5);
	decoder *d = (decoder *)calloc(1, sizeof *d);
	if (!codec || !d) {
		free(d);
		return NULL;
	}
	av_log_set_level(AV_LOG_QUIET);   /* a damaged frame is the caller's business */
	d->w = w;
	d->h = h;
	d->ctx = avcodec_alloc_context3(codec);
	d->frame = av_frame_alloc();
	d->packet = av_packet_alloc();
	if (d->ctx) {
		d->ctx->width = w;
		d->ctx->height = h;
		d->ctx->thread_count = 1;
	}
	if (!d->ctx || !d->frame || !d->packet || avcodec_open2(d->ctx, codec, NULL) < 0) {
		pb_video_close(d);
		return NULL;
	}
	return d;
}

int pb_video_decode(void *p, const uint8_t *data, size_t size, pb_video_picture *out)
{
	decoder *d = (decoder *)p;
	if (!d || !out) return -1;
	if (!size) return 0;   /* an empty chunk */
	if (!data || size > (1u << 26)) return -1;
	av_packet_unref(d->packet);
	if (av_new_packet(d->packet, (int)size) < 0) return -1;   /* a copy, with the zero bytes behind it that the decoder reads ahead into */
	memcpy(d->packet->data, data, size);
	int r = avcodec_send_packet(d->ctx, d->packet);
	av_packet_unref(d->packet);
	if (r < 0) return -1;
	r = avcodec_receive_frame(d->ctx, d->frame);   /* (this decoder has no delay: a packet gives its picture at once, or none) */
	if (r == AVERROR(EAGAIN)) return 0;            /* the two-byte frame "as before" */
	const AVFrame *f = d->frame;
	if (r < 0 || f->width != d->w || f->height != d->h || f->format != AV_PIX_FMT_YUV410P) return -1;
	out->w = f->width;
	out->h = f->height;
	for (int i = 0; i < 3; i++) {
		if (!f->data[i]) return -1;
		out->plane[i] = f->data[i];
		out->stride[i] = f->linesize[i];
	}
	return 1;
}
