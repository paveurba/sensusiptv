/* halve.h - lines of a large picture at half the size. The unit's screen is 748 pixels wide: 1920 are four times the work and memory for nothing. */
#pragma once
#include "util/util.h"
/* n pixels of brightness into n/2, each the middle of two; both ends at whole words, n a multiple of 8 */
static inline void halve_y(u8 *to, const u8 *from, u32 n)
{
  const u32 *f = (const u32 *)(const void *)from;
  u32 *t = (u32 *)(void *)to;
  for (; n >= 8; n -= 8, f += 2) {
    u32 a = (((f[0] & 0x00FF00FFu) + (f[0] >> 8 & 0x00FF00FFu)) >> 1) & 0x00FF00FFu, b = (((f[1] & 0x00FF00FFu) + (f[1] >> 8 & 0x00FF00FFu)) >> 1) & 0x00FF00FFu;
    *t++ = (a & 0xFF) | (a >> 8 & 0xFF00) | (b & 0xFF) << 16 | (b & 0xFF0000) << 8;
  }
}
/* n bytes of colour, in pairs, into n/2: every second pair */
static inline void halve_uv(u8 *to, const u8 *from, u32 n)
{
  const u32 *f = (const u32 *)(const void *)from;
  u32 *t = (u32 *)(void *)to;
  for (; n >= 8; n -= 8, f += 2) *t++ = (f[0] & 0xFFFF) | f[1] << 16;
}
