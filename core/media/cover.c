/* cover.c - see cover.h. The decoder is stb_image by Sean Barrett (third_party/stb). */
#include "media/cover.h"
#include "platform/platform.h"

#define STBI_MALLOC(n) pl_alloc((u32)(n))
#define STBI_REALLOC_SIZED(p, had, n) again(p, (u32)(had), (u32)(n))
#define STBI_FREE(p) pl_free(p)
#define STBI_ASSERT(x) ((void)0)
#define STBI_ONLY_JPEG
#define STBI_NO_STDIO
#define STBI_NO_LINEAR
#define STBI_NO_HDR
#define STBI_NO_SIMD
#define STBI_NO_THREAD_LOCALS
#define STBI_MAX_DIMENSIONS 4096
#define STB_IMAGE_STATIC
#define STB_IMAGE_IMPLEMENTATION
#define abs(x) __builtin_abs(x)
#pragma clang diagnostic push
#pragma clang diagnostic ignored "-Wunused-function"
#pragma clang diagnostic ignored "-Wunused-parameter"
#pragma clang diagnostic ignored "-Wsign-compare"
#include "../third_party/stb/stb_image.h"
#pragma clang diagnostic pop
#undef abs

static u32 crc_table[256];
static u32 crc(u32 c, const u8 *p, u32 n) { while (n--) c = crc_table[(c ^ *p++) & 255] ^ c >> 8; return c; }
static void be(u8 *p, u32 v) { p[0] = (u8)(v >> 24); p[1] = (u8)(v >> 16); p[2] = (u8)(v >> 8); p[3] = (u8)v; }
static void chunk(st_buf *b, const char *name, const u8 *p, u32 n)
{
  u8 t[8];
  be(t, n); memcpy(t + 4, name, 4);
  sb_add(b, t, 8);
  if (n) sb_add(b, p, n);
  be(t, ~crc(crc(~0u, (const u8 *)name, 4), p, n));
  sb_add(b, t, 4);
}

int cover_png(const u8 *jpeg, u32 n, int w, int h, st_buf *out)
{
  int sw = 0, sh = 0, comp = 0, x, y, cw, ch;
  u8 head[13], *px, *z, *o;
  u32 row = (u32)w * 3 + 1, raw = row * (u32)h, a = 1, b = 0, i, size = 2 + raw + (raw / 65535 + 1) * 5 + 4;
  if (w < 8 || h < 8 || w > 800 || h > 800) return -1;
  if (!crc_table[1]) for (i = 256; i-- > 0; ) { u32 c = i; for (x = 0; x < 8; x++) c = c & 1 ? 0xEDB88320u ^ c >> 1 : c >> 1; crc_table[i] = c; }
  px = stbi_load_from_memory(jpeg, (int)n, &sw, &sh, &comp, 3);
  if (!px) return -1;
  z = pl_alloc(size + raw);
  if (!z) { pl_free(px); return -1; }
  o = z + size;                                        /* the rows, each with a 0 before it; the size that was asked for of the server is most often this one already */
  if (sw * h > sh * w) { ch = sh; cw = sh * w / h; } else { cw = sw; ch = sw * h / w; }
  if (cw < 1) cw = 1;
  if (ch < 1) ch = 1;
  for (y = 0; y < h; y++) {
    const u8 *from = px + ((sh - ch) / 2 + y * ch / h) * sw * 3 + (sw - cw) / 2 * 3;
    u8 *to = o + (u32)y * row;
    *to++ = 0;
    if (cw == w) memcpy(to, from, (u32)w * 3);
    else for (x = 0; x < w; x++, to += 3) { const u8 *q = from + x * cw / w * 3; to[0] = q[0]; to[1] = q[1]; to[2] = q[2]; }
  }
  pl_free(px);
  for (i = 0; i < raw; ) { u32 k = raw - i > 3800 ? 3800 : raw - i; while (k--) { a += o[i++]; b += a; } a %= 65521; b %= 65521; }
  {
    u8 *p = z;
    *p++ = 0x78; *p++ = 1;
    for (i = 0; i < raw; ) {
      u32 k = raw - i > 65535 ? 65535 : raw - i;
      *p++ = i + k == raw; *p++ = (u8)k; *p++ = (u8)(k >> 8); *p++ = (u8)~k; *p++ = (u8)(~k >> 8);
      memcpy(p, o + i, k); p += k; i += k;
    }
    be(p, b << 16 | a); p += 4;
    size = (u32)(p - z);
  }
  sb_add(out, "\x89PNG\r\n\x1a\n", 8);
  be(head, (u32)w); be(head + 4, (u32)h); head[8] = 8; head[9] = 2; head[10] = head[11] = head[12] = 0;
  chunk(out, "IHDR", head, 13); chunk(out, "IDAT", z, size); chunk(out, "IEND", 0, 0);
  pl_free(z);
  return out->failed ? -1 : 0;
}
