/* pb_video.h v1 (VID1, docs/PORT_VIDEO.md): the movie decoder behind a small C interface, in a library of its own (pb_video.dll, libpb_video.so,
 * libpb_video.dylib). The library holds FFmpeg's Indeo 5 decoder (LGPL 2.1 or later); the program loads it while it runs, so anybody can put
 * another one with the same five functions in its place. The program works without it (movies are then skipped). */
#ifndef PB_VIDEO_H
#define PB_VIDEO_H
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define PB_VIDEO_ABI 1

/* 8-bit Y, U, V, the usual video range (16..235, 16..240); U and V have one sample for 4 x 4 pixels: (w + 3) / 4 by (h + 3) / 4 */
typedef struct {
	int w, h;
	const uint8_t *plane[3];   /* valid until the next call with the same decoder */
	int stride[3];
} pb_video_picture;

#if defined(_WIN32) && defined(PB_VIDEO_BUILD)
#define PB_VIDEO_API __declspec(dllexport)
#elif defined(PB_VIDEO_BUILD) && defined(__GNUC__)
#define PB_VIDEO_API __attribute__((visibility("default")))
#else
#define PB_VIDEO_API
#endif

PB_VIDEO_API int pb_video_abi(void);                                      /* PB_VIDEO_ABI */
PB_VIDEO_API const char *pb_video_info(void);                             /* what is inside, for people */
PB_VIDEO_API void *pb_video_open(uint32_t fourcc, int w, int h);          /* "IV50" as in the file, first letter lowest; null: not possible */
/* one frame of the file: 1 = `out` is a new picture; 0 = nothing new, the last picture stays; -1 = damaged. Any bytes are safe */
PB_VIDEO_API int pb_video_decode(void *decoder, const uint8_t *data, size_t size, pb_video_picture *out);
PB_VIDEO_API void pb_video_close(void *decoder);

#ifdef __cplusplus
}
#endif
#endif
