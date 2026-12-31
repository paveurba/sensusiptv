/* ts.c - see ts.h. After ISO/IEC 13818-1 and, for the settings of the pictures, ITU-T H.264 7.3.2.1. */
#include "media/ts.h"
#include "platform/platform.h"

#define PES_MOST (3u << 20)

void ts_init(ts *t) { memset(t, 0, sizeof *t); t->pmt = t->vpid = t->apid = -1; }
void ts_free(ts *t) { pl_free(t->pes[0].p); pl_free(t->pes[1].p); memset(t->pes, 0, sizeof t->pes); }
void ts_reset(ts *t) { t->pmt = t->vpid = t->apid = -1; t->known = 0; t->pes[0].on = t->pes[1].on = 0; t->pes[0].n = t->pes[1].n = 0; }

static void deliver(ts *t, int k)
{
  if (t->pes[k].on && t->pes[k].n) (k ? t->audio : t->video)(t->ctx, t->pes[k].p, t->pes[k].n, t->pes[k].pts);
  t->pes[k].on = 0; t->pes[k].n = 0;
}

static void gather(ts *t, int k, const u8 *p, u32 n)
{
  if (!t->pes[k].on || !n) return;
  if (t->pes[k].n + n > t->pes[k].cap) {
    u32 cap = t->pes[k].cap ? t->pes[k].cap : 65536;
    u8 *b;
    while (cap < t->pes[k].n + n) cap *= 2;
    b = cap <= PES_MOST ? pl_alloc(cap) : 0;
    if (!b) { t->pes[k].on = 0; t->broken++; return; }
    memcpy(b, t->pes[k].p, t->pes[k].n);
    pl_free(t->pes[k].p);
    t->pes[k].p = b; t->pes[k].cap = cap;
  }
  memcpy(t->pes[k].p + t->pes[k].n, p, n);
  t->pes[k].n += n;
}

/* the 33 bits of a time, of 90 a millisecond, as ms */
static u32 stamp(const u8 *p)
{
  u32 hi = (u32)p[0] >> 1 & 7, mid = ((u32)p[1] << 8 | p[2]) >> 1, lo = ((u32)p[3] << 8 | p[4]) >> 1, all;
  /* (hi * 2^30 + rest) / 90 without a 64-bit division: 2^30 = 90 * 11930464 + 64 */
  all = mid << 15 | lo;
  return hi * 11930464u + all / 90u + (hi * 64u + all % 90u) / 90u;
}

static void begin_pes(ts *t, int k, const u8 *p, u32 n)
{
  deliver(t, k);
  if (n < 9 || p[0] || p[1] || p[2] != 1) { t->broken++; return; }
  u32 head = 9u + p[8];
  if (head > n) { t->broken++; return; }
  if (!(p[7] & 0x80) || p[8] < 5) return;              /* without a time it is of no use here */
  t->pes[k].on = 1;
  t->pes[k].pts = stamp(p + 9);
  gather(t, k, p + head, n - head);
}

/* a table that fits into one packet, as nearly all do */
static void table(ts *t, int pid, const u8 *p, u32 n)
{
  if (n < 1 || 1u + p[0] + 8 > n) return;
  n -= 1u + p[0]; p += 1 + p[0];
  u32 len = ((u32)p[1] & 15) << 8 | p[2];
  if (len + 3 > n || len < 9) return;
  const u8 *end = p + 3 + len - 4;
  if (!pid && p[0] == 0) {
    for (p += 8; p + 4 <= end; p += 4) if (p[0] | p[1]) { t->pmt = (p[2] & 31) << 8 | p[3]; return; }
  } else if (pid && p[0] == 2) {
    int v = -1, a = -1, apid[TS_SOUNDS], n_ = 0, vk = 0, ak = 0;
    if (len < 13) return;
    p += 12 + (((u32)p[10] & 15) << 8 | p[11]);
    for (; p + 5 <= end; p += 5 + (((u32)p[3] & 15) << 8 | p[4])) {
      int id = (p[1] & 31) << 8 | p[2], k = p[0];
      const u8 *d = p + 5, *stop = d + (((u32)p[3] & 15) << 8 | p[4]);
      if (stop > end) stop = end;
      if (k == 0x1B && v < 0) { v = id; vk = k; }
      if ((k == 0x24 || k == 1 || k == 2 || k == 0x10) && !vk) vk = k;      /* H.265, MPEG-1, -2, -4 */
      if ((k == 3 || k == 4 || k == 0x11 || k == 0x81 || k == 0x87) && !ak) ak = k;      /* MPEG sound, LATM, AC-3 */
      if (k == 0x0F && n_ < TS_SOUNDS) {
        char *l = t->lang[n_];
        l[0] = 0; ak = k;
        for (; d + 2 <= stop && d + 2 + d[1] <= stop; d += 2 + d[1]) if (d[0] == 10 && d[1] >= 3) { int j; for (j = 0; j < 3; j++) l[j] = d[2 + j] >= ' ' && d[2 + j] < 127 ? (char)d[2 + j] : '?'; l[3] = 0; }
        apid[n_++] = id;
      }
    }
    t->chosen = 0;
    if (t->want >= 0) t->chosen = t->want < n_ ? t->want : 0;
    else { int j; for (j = n_ - 1; j >= 0; j--) if (t->prefer[0] && st_eq(t->lang[j], t->prefer)) t->chosen = j; }
    if (n_) a = apid[t->chosen];
    if (a != t->apid) { t->pes[1].on = 0; t->pes[1].n = 0; }
    t->sounds = n_; t->vkind = vk; t->akind = ak;
    t->vpid = v; t->apid = a; t->known = 1;
    if (t->table) t->table(t->ctx);
  }
}

void ts_push(ts *t, const u8 *p, u32 n)
{
  const u8 *end = p + n;
  while (p + 188 <= end) {
    if (p[0] != 0x47) { p++; t->broken++; continue; }
    int pid = (p[1] & 31) << 8 | p[2], start = p[1] >> 6 & 1, has = p[3] >> 4 & 3;
    u32 at = 4;
    if (has & 2) at += 1u + p[4];
    if (has & 1 && at < 188 && !(p[1] & 0x80)) {
      const u8 *b = p + at;
      u32 k = 188 - at;
      if (!pid || pid == t->pmt) { if (start) table(t, pid, b, k); }
      else if (pid == t->vpid || pid == t->apid) { int w = pid == t->apid; if (start) begin_pes(t, w, b, k); else gather(t, w, b, k); }
    }
    p += 188;
  }
  deliver(t, 0); deliver(t, 1);                        /* a segment ends with whole pictures and frames */
}

/* ---- the settings of the pictures ---- */
typedef struct { const u8 *p; u32 at, end; } bits;
static u32 bit(bits *b) { u32 v = b->at < b->end ? b->p[b->at >> 3] >> (7 - (b->at & 7)) & 1u : 0; b->at++; return v; }
static u32 some(bits *b, int n) { u32 v = 0; while (n--) v = v << 1 | bit(b); return v; }
static u32 ue(bits *b) { int z = 0; while (!bit(b) && z < 32 && b->at < b->end) z++; return z >= 32 ? 0 : (1u << z) - 1 + some(b, z); }
static int se(bits *b) { u32 v = ue(b); return v & 1 ? (int)(v + 1) / 2 : -(int)(v / 2); }

static int sps_read(const u8 *p, u32 n, sps_info *s)
{
  static const u8 SAR[17][2] = { { 1, 1 }, { 1, 1 }, { 12, 11 }, { 10, 11 }, { 16, 11 }, { 40, 33 }, { 24, 11 }, { 20, 11 }, { 32, 11 }, { 80, 33 }, { 18, 11 }, { 15, 11 }, { 64, 33 }, { 160, 99 }, { 4, 3 }, { 3, 2 }, { 2, 1 } };
  u8 raw[256];
  u32 m = 0, i, chroma = 1, wide, high, whole, l = 0, r = 0, t = 0, d = 0;
  bits b;
  for (i = 0; i < n && m < sizeof raw; i++) { if (i >= 2 && p[i] == 3 && !p[i - 1] && !p[i - 2]) continue; raw[m++] = p[i]; }
  if (m < 5) return 0;
  memset(s, 0, sizeof *s);
  b.p = raw; b.at = 8; b.end = m * 8;
  s->profile = (int)some(&b, 8); some(&b, 8); s->level = (int)some(&b, 8); ue(&b);
  if (s->profile == 100 || s->profile == 110 || s->profile == 122 || s->profile == 244 || s->profile == 44 || s->profile == 83 || s->profile == 86 || s->profile == 118 || s->profile == 128) {
    chroma = ue(&b);
    if (chroma == 3) bit(&b);
    ue(&b); ue(&b); bit(&b);
    if (bit(&b)) for (i = 0; i < (chroma == 3 ? 12u : 8u); i++) if (bit(&b)) {
      int last = 8, next = 8, k;
      for (k = 0; k < (i < 6 ? 16 : 64); k++) { if (next) next = (last + se(&b) + 256) & 255; if (next) last = next; }
    }
  }
  ue(&b);
  i = ue(&b);
  if (i == 0) ue(&b);
  else if (i == 1) { u32 k; bit(&b); se(&b); se(&b); k = ue(&b); if (k > 255) return 0; while (k--) se(&b); }
  s->refs = (int)ue(&b); bit(&b);
  wide = ue(&b) + 1; high = ue(&b) + 1; whole = bit(&b);
  if (!whole) bit(&b);
  bit(&b);
  if (bit(&b)) { l = ue(&b); r = ue(&b); t = ue(&b); d = ue(&b); }
  s->interlaced = !whole;
  s->sar_w = s->sar_h = 1;
  if (bit(&b) && bit(&b)) {
    u32 k = some(&b, 8);
    if (k == 255) { s->sar_w = (int)some(&b, 16); s->sar_h = (int)some(&b, 16); }
    else if (k < 17) { s->sar_w = SAR[k][0]; s->sar_h = SAR[k][1]; }
    if (s->sar_w <= 0 || s->sar_h <= 0) s->sar_w = s->sar_h = 1;
  }
  if (b.at > b.end + 8 || wide > 256 || high > 256) return 0;
  whole = whole ? 1 : 2;
  s->w = (int)(wide * 16) - (int)((l + r) * (chroma == 1 || chroma == 2 ? 2 : 1));
  s->h = (int)(high * 16 * whole) - (int)((t + d) * (chroma == 1 ? 2 : 1) * whole);
  return s->w >= 16 && s->h >= 16;
}

int sps_find(const u8 *p, u32 n, sps_info *s)
{
  u32 i, k;
  for (i = 0; i + 4 < n; i++) {
    if (p[i] || p[i + 1] || p[i + 2] != 1) continue;
    int kind = p[i + 3] & 31;
    if (kind == 1 || kind == 5) return 0;              /* the picture itself: no settings before it */
    if (kind == 7) { for (k = i + 4; k + 2 < n && !(p[k] == 0 && p[k + 1] == 0 && p[k + 2] <= 1); k++) {} return sps_read(p + i + 3, (k + 2 < n ? k : n) - i - 3, s); }
    i += 2;
  }
  return 0;
}
