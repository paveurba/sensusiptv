/* own.c - see own.h. After Android Auto+'s clusterdec.c, where the same decoder draws the map in a car. */
#include "own.h"
#include "platform/platform.h"
#include "../../h264/h264.h"

#ifndef ST_IHU
void *ihu_alloc(size_t n) { return pl_alloc((u32)n); }      /* zeroed as well */
void ihu_free(void *p) { pl_free(p); }
#else
void *ihu_alloc(size_t n);
void ihu_free(void *p);
#endif

enum { SLICE = 1, WHOLE = 5, SPS = 7, PPS = 8, MOST = 2 << 20 };
static u8 *in;                                        /* what the decoder is given: a copy with zero bytes after it */
static u32 in_room;
static int ready;

static u32 next_code(const u8 *p, u32 n, u32 at)      /* where the next 00 00 01 is, or n */
{
  for (; at + 3 <= n; at++) {
    if (p[at + 2] > 1) at += 2;
    else if (!p[at] && !p[at + 1] && p[at + 2] == 1) return at;
  }
  return n;
}

int own_whole(const u8 *p, u32 n)
{
  u32 at;
  for (at = next_code(p, n, 0); at + 3 < n; at = next_code(p, n, at + 3)) { int t = p[at + 3] & 31; if (t == WHOLE) return 1; if (t == SLICE) return 0; }
  return 0;
}
int own_spare(const u8 *p, u32 n)
{
  u32 at;
  for (at = next_code(p, n, 0); at + 3 < n; at = next_code(p, n, at + 3)) { int t = p[at + 3] & 31; if (t == WHOLE) return 0; if (t == SLICE) return !(p[at + 3] & 0x60); }
  return 0;
}

int own_open(void) { own_close(); return ready = h264_open(); }
void own_close(void) { h264_close(); if (in) ihu_free(in); in = 0; in_room = 0; ready = 0; }
void own_quick(int on) { h264_quick(on); }
u32 own_most(void) { return h264_most; }

static int broken(void)
{
  if (!h264_dead()) h264_forget();
  if (h264_dead()) ready = h264_open();               /* it stopped in the middle of something. The parameter sets come again with the next whole picture */
  return -1;
}

int own_decode(const u8 *p, u32 n, own_picture *out)
{
  h264_picture got;
  u32 at, end, fill = 0;
  int slices = 0;
  if (!ready || n > MOST) return -1;
  if (n + H264_PADDING > in_room) {
    if (in) ihu_free(in);
    in_room = n + n / 2 + 65536;
    if (!(in = ihu_alloc(in_room))) { in_room = 0; return broken(); }
  }
  for (at = next_code(p, n, 0); at + 3 < n; at = end) {      /* only what makes the picture: no supplemental information, no delimiters */
    int t = p[at + 3] & 31;
    end = next_code(p, n, at + 3);
    if (t != SLICE && t != WHOLE && t != SPS && t != PPS) continue;
    slices += t == SLICE || t == WHOLE;
    memcpy(in + fill, p + at, end - at); fill += end - at;
  }
  if (!fill) return 0;
  memset(in + fill, 0, H264_PADDING);
  if (h264_decode(in, (int)fill, &got) != 1) return slices || h264_dead() ? broken() : 0;
  out->y = got.y; out->u = got.u; out->v = got.v; out->y_row = got.y_row; out->uv_row = got.uv_row; out->w = got.w; out->h = got.h;
  return 1;
}
