/* qr.c - a text as a QR picture, by Project Nayuki's generator (third_party/qrcodegen) */
#include "util/util.h"
#define assert(x) ((void)0)                            /* also in the PC build, so that both are the same */
#ifndef LONG_MAX
#define LONG_MAX __LONG_MAX__
#endif
#define abs(x) __builtin_abs(x)
#define labs(x) __builtin_labs(x)
#define strlen st_len
#define memmove qr_move
static void qr_move(void *to, const void *from, unsigned long long n)
{
  u8 *a = to; const u8 *b = from;
  if (a < b) while (n--) *a++ = *b++; else while (n--) a[n] = b[n];
}
#define strchr qr_chr
static const char *qr_chr(const char *s, int c) { for (; *s; s++) if (*s == (char)c) return s; return c ? 0 : s; }
#include "../third_party/qrcodegen/qrcodegen.c"
#include "qr.h"

int qr_make(const char *text, char *out, unsigned cap)
{
  static uint8_t q[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION_MAX)], t[qrcodegen_BUFFER_LEN_FOR_VERSION(QR_VERSION_MAX)];
  int n, x, y;
  if (!qrcodegen_encodeText(text, t, q, qrcodegen_Ecc_MEDIUM, 1, QR_VERSION_MAX, qrcodegen_Mask_AUTO, true)) return 0;
  n = qrcodegen_getSize(q);
  if ((unsigned)(n * n) >= cap) return 0;
  for (y = 0; y < n; y++) for (x = 0; x < n; x++) *out++ = qrcodegen_getModule(q, x, y) ? '1' : '0';
  *out = 0;
  return n;
}
