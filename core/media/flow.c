/* flow.c - see flow.h */
#include "media/flow.h"
#include "platform/platform.h"

#define RING (RATE * 4)                               /* pairs: four seconds */
#define FIRST (RATE * 6 / 10)                         /* so much before it begins, */
#define AGAIN (RATE * 3 / 2)                          /* and so much after it has run dry */
#define MARKS 8

static pl_mutex mx;
static short *ring;
static u32 in, out;                                   /* pairs since the start; they may wrap */
static struct { u32 at, pts; int tag; } mark[MARKS];  /* where a title or a jump begins: this pair is of this time */
static u32 mark_in, mark_out;
static u32 want, late;
static int running, ended, gather, begun;
static u32 next_pts, frac;                             /* the time the next pair should have; how far the resampler is between two */
static int next_tag, fresh;
static short last[2];

void pcm_start(void) { mx = pl_mutex_new(); ring = pl_alloc(RING * 4); }

void pcm_flush(u32 epoch)
{
  pl_take(mx);
  want = epoch; out = in; mark_out = mark_in = 0; ended = 0; gather = 1; begun = 0; fresh = 1; frac = 0; last[0] = last[1] = 0;
  pl_give(mx);
}
void pcm_run(int on) { pl_take(mx); running = on; pl_give(mx); }
void pcm_late(u32 ms) { late = ms; }
void pcm_end(u32 epoch) { pl_take(mx); if (epoch == want) ended = 1; pl_give(mx); }

/* under the lock, with room */
static void add(short l, short r) { short *p = ring + in % RING * 2; p[0] = l; p[1] = r; in++; }

static int room(u32 epoch, u32 n)                     /* takes the lock; 0 without it: the epoch is over */
{
  for (;;) {
    pl_take(mx);
    if (epoch != want) { pl_give(mx); return 0; }
    if (RING - (in - out) >= n) return 1;
    pl_give(mx);
    pl_sleep(10);
  }
}

int pcm_put(u32 epoch, int tag, const short *p, u32 n, int rate, u32 pts, u32 from)
{
  u32 i;
  if (!ring) return 0;
  if (pts < from && (from - pts) < 0x7fffffffu) {     /* before where it is to begin */
    u32 cut = (from - pts) * ((u32)rate / 100) / 10;
    if (cut >= n) return epoch == want;
    p += 2 * cut; n -= cut; pts = from;
  }
  if (!room(epoch, 1)) return 0;
  if (!fresh && tag == next_tag) {
    int gap = (int)(pts - next_pts);
    if (gap > 60 && gap < 20000) {                    /* a hole in the stream: silence, so that sound and pictures stay together */
      u32 k = (u32)gap * (RATE / 1000);
      pl_give(mx);
      while (k) { u32 m = k > 960 ? 960 : k; if (!room(epoch, m)) return 0; for (i = 0; i < m; i++) add(0, 0); pl_give(mx); k -= m; }
      if (!room(epoch, 1)) return 0;
      next_pts = pts;
    } else if (gap < -60 && gap > -20000) {           /* it was there already */
      u32 cut = (u32)-gap * ((u32)rate / 100) / 10;
      if (cut >= n) { pl_give(mx); return 1; }
      p += 2 * cut; n -= cut;
    } else if (gap <= -20000 || gap >= 20000) fresh = 1;
  }
  if (fresh || tag != next_tag) {
    if (mark_in - mark_out >= MARKS) mark_out++;
    mark[mark_in % MARKS].at = in; mark[mark_in % MARKS].pts = pts; mark[mark_in % MARKS].tag = tag; mark_in++;
    next_pts = pts; next_tag = tag; fresh = 0; frac = 0;
  }
  pl_give(mx);
  next_pts = pts + n * 10u / ((u32)rate / 100);        /* of this piece, not summed up: no error grows */
  while (n) {
    u32 k = n > 480 ? 480 : n;
    if (!room(epoch, k * 2)) return 0;
    if (rate == (int)RATE) for (i = 0; i < k; i++) add(p[2 * i], p[2 * i + 1]);
    else {
      u32 step = ((u32)rate << 14) / RATE;            /* straight lines between the samples do */
      for (i = 0; i < k; i++) {
        for (; frac < 1u << 14; frac += step) add((short)(last[0] + ((p[2 * i] - last[0]) * (int)frac >> 14)), (short)(last[1] + ((p[2 * i + 1] - last[1]) * (int)frac >> 14)));
        frac -= 1u << 14;
        last[0] = p[2 * i]; last[1] = p[2 * i + 1];
      }
    }
    pl_give(mx);
    p += 2 * k; n -= k;
  }
  return 1;
}

int pcm_take(short *to, u32 n)
{
  u32 have, i;
  if (!ring) return 0;
  pl_take(mx);
  have = in - out;
  if (gather && (have >= (begun ? AGAIN : FIRST) || ended)) gather = 0;
  if (!running || gather) n = 0;
  else if (have <= n) { n = have; if (!ended) gather = 1; }
  if (n) begun = 1;
  for (i = 0; i < n; i++) { const short *p = ring + (out + i) % RING * 2; to[2 * i] = p[0]; to[2 * i + 1] = p[1]; }
  out += n;
  while (mark_in - mark_out > 1 && (int)(out - mark[(mark_out + 1) % MARKS].at) > (int)(late * (RATE / 1000))) mark_out++;
  pl_give(mx);
  return (int)n;
}

void pcm_where(pcm_now *w)
{
  memset(w, 0, sizeof *w);
  if (!ring) return;
  pl_take(mx);
  w->epoch = want; w->begun = begun; w->dry = running && gather; w->over = ended && in == out;
  w->ahead = (in - out) / (RATE / 1000);
  if (mark_in != mark_out) {
    u32 k = mark_out % MARKS, gone = (out - mark[k].at) / (RATE / 1000);
    if ((int)(out - mark[k].at) < 0) gone = 0;
    w->tag = mark[k].tag;
    w->ms = mark[k].pts + (gone > late ? gone - late : 0);
  } else w->tag = -1;
  pl_give(mx);
}

/* ---- pictures ---- */
#define PICS 160
#define BYTES (5u << 20)
static vpic q[PICS];
static u32 q_in, q_out, q_bytes;

int vq_put(u32 epoch, const u8 *p, u32 n, u32 pts, int w, int h)
{
  for (;;) {
    pl_take(mx);
    if (epoch != want) { pl_give(mx); return 0; }
    if (q_in - q_out < PICS && (!q_bytes || q_bytes + n <= BYTES)) break;
    pl_give(mx);
    pl_sleep(10);
  }
  vpic *v = &q[q_in % PICS];
  if (v->cap < n || v->cap > 2 * n + 16384) {         /* not kept much too large either: in time each place would have held one of the largest pictures */
    pl_free(v->p); v->p = pl_alloc((n + 8191) & ~8191u); v->cap = v->p ? (n + 8191) & ~8191u : 0;
  }
  if (v->cap >= n) { memcpy(v->p, p, n); v->n = n; v->epoch = epoch; v->pts = pts; v->w = w; v->h = h; q_bytes += n; q_in++; }
  pl_give(mx);
  return 1;
}

int vq_take(vpic *to)
{
  int got = 0;
  if (!mx) return 0;
  pl_take(mx);
  while (q_in != q_out && !got) {
    vpic *v = &q[q_out++ % PICS], t = *to;
    q_bytes -= v->n;
    if (v->epoch == want) { *to = *v; v->p = t.p; v->cap = t.cap; got = 1; if (v->cap > 32768) { pl_free(v->p); v->p = 0; v->cap = 0; } }      /* the buffers change places */
  }
  pl_give(mx);
  return got;
}
u32 vq_waiting(void) { return q_in - q_out; }
