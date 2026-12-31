/* own.h - the app's own decoder for the pictures of films: FFmpeg's H.264 decoder (third_party/ffmpeg, put together in h264/), which runs on
 * the processor. The same one in the car and in the preview on a PC. One decoder, used by one thread. */
#pragma once
#include "util/util.h"
#ifdef __cplusplus
extern "C" {
#endif
#define OWN_STACK_PAGES 16                            /* what its thread needs to have touched */
typedef struct { const u8 *y, *u, *v; int y_row, uv_row, w, h; } own_picture;
int own_open(void);                                   /* 1: ready */
void own_close(void);
/* One coded picture, start codes and all; the decoded one is that very picture, and it stays until the next call. They come in the order in which
 * they were coded, not in that in which they are shown. 1: there it is; 0: there was no picture in it; -1: broken, go on with one that needs no other */
int own_decode(const u8 *p, u32 n, own_picture *out);
int own_whole(const u8 *p, u32 n);                    /* 1: a picture that needs no other (IDR) */
int own_spare(const u8 *p, u32 n);                    /* 1: no other picture needs this one: it may be left out */
void own_quick(int on);                               /* 1: less work for pictures that no other needs, which then look a little coarser */
u32 own_most(void);                                   /* the most memory it has had, in bytes */
#ifdef __cplusplus
}
#endif
