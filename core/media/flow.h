/* flow.h - between the player and the unit: the sound that waits to be heard, with the clock that comes from it, and the pictures that
 * wait to be decoded. The player puts in, the unit's sound and picture threads take out (on a PC: pc_out.c). */
#pragma once
#include "util/util.h"
#ifdef __cplusplus
extern "C" {
#endif
#define RATE 48000u

/* ---- sound ---- */
void pcm_start(void);                                 /* once */
void pcm_flush(u32 epoch);                            /* all that waits is dropped; only sound of this epoch is taken from now on */
/* Pairs of samples from `pts` on. tag: which title of the queue. Waits while there is no room; gives 0 when the epoch is over.
 * from: what lies before this time is left out */
int pcm_put(u32 epoch, int tag, const short *pairs, u32 frames, int rate, u32 pts, u32 from);
void pcm_end(u32 epoch);                              /* nothing more will come */
void pcm_run(int on);                                 /* 1: playing, 0: paused */
int pcm_take(short *out, u32 frames);                 /* the sound thread: how many it got; the rest is silence. Never waits */
void pcm_late(u32 ms);                                /* the sound thread: so long after pcm_take it is heard */
typedef struct { u32 epoch, ms, ahead; int tag, begun, dry, over; } pcm_now;     /* ms: what is being heard now; ahead: ms that wait; dry: it has run out and gathers; over: all was heard */
void pcm_where(pcm_now *w);

/* ---- pictures ---- */
typedef struct { u8 *p; u32 n, cap, epoch, pts; int w, h; } vpic;       /* one coded picture, start codes and all */
int vq_put(u32 epoch, const u8 *p, u32 n, u32 pts, int w, int h);        /* waits while it is full; 0: the epoch is over */
int vq_take(vpic *to);                                /* the decoder's thread: 1 got one (into its own buffer), 0 nothing there */
u32 vq_waiting(void);
#ifdef __cplusplus
}
#endif
