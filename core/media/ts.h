/* ts.h - takes an MPEG transport stream apart: one H.264 and one AAC stream, as they come in HLS */
#pragma once
#include "util/util.h"

#define TS_SOUNDS 8
typedef struct {
  void (*video)(void *ctx, const u8 *p, u32 n, u32 pts);       /* one picture, with start codes. pts: in ms, modulo 2^32/90 */
  void (*audio)(void *ctx, const u8 *p, u32 n, u32 pts);       /* whole ADTS frames */
  void (*table)(void *ctx);                           /* the list of streams was read (again), or 0 */
  void *ctx;
  int want, chosen, sounds; char lang[TS_SOUNDS][8], prefer[8];      /* which of its sounds is wanted, -1: the one in the language `prefer`, else the first; which it is; how many AAC ones there are, and their languages */
  int vkind, akind;                                   /* the kind numbers of the first picture and sound stream, also of ones that are not taken; 0: none */
  int pmt, vpid, apid;                                /* -1: not known; vpid, apid also: there is none */
  int known;                                          /* the list of streams has been read */
  struct { u8 *p; u32 n, cap, pts; int on; } pes[2];   /* 0 the picture, 1 the sound that is being put together */
  u32 broken;                                         /* packets that were not what they should be */
} ts;

void ts_init(ts *t);
void ts_free(ts *t);
void ts_reset(ts *t);                                 /* before a segment that does not follow the last one */
void ts_push(ts *t, const u8 *p, u32 n);              /* a whole segment */

/* what the settings of an H.264 stream say. 1: read */
typedef struct { int w, h, sar_w, sar_h, level, profile, refs, interlaced; } sps_info;
int sps_find(const u8 *p, u32 n, sps_info *s);        /* in a picture with start codes; 0: there are none in it */
