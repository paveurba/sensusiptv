/* player.c - plays a channel: a list of pieces (HLS) that grows at its end while old ones fall away at its beginning.
 *
 *   [loader: follows the list, fetches pieces] -> pieces -> [feeder: takes them apart, decodes the sound] -> flow.c -> the unit
 *   [watcher: what has to happen by itself]
 *
 * A piece is fetched whole, and once more if the connection breaks, which is what makes this work on the road. H.264 and AAC can be played.
 *
 * Each start begins a new epoch: whatever belongs to an older one is dropped wherever it is. The time counts from the start of the channel;
 * where the stream's own times jump, they are fitted on again (time_of).
 *
 * From aaayd's Plex client for Sensus, whose server makes what the unit can play. Here the channel comes as it is. */
#include "app.h"
#include "platform/platform.h"
#include "media/aac.h"
#include "media/flow.h"
#include "media/ts.h"

#define QUEUE 400
#define PIECES 24
#define PIECE_BYTES (16u << 20)                        /* waiting, all together */
#define PIECE_MOST (12u << 20)
#define AHEAD 75000u                                   /* ms that are fetched ahead of what is heard */
#define SEGS 4000
#define BEHIND 3                                       /* so many pieces before the end of a live list it begins */

static pl_mutex mx;
static channel *q; static int q_n, q_i;
static volatile u32 epoch;                             /* grows with each start and stop */
static volatile int paused, pictures = PIC_NONE, dared, ours, lost_ours, too_slow;
/* whether the car drives, and whether a passenger said they are not the driver. That is asked once per drive: it holds through short
 * stops, and ends when the car has stood for PARKED_LONG or the app ends. The car's thread, the video thread and the screens all use
 * these, so only under car_mx. */
static pl_mutex car_mx;
static int parked_ = -1, passenger, stood_long;
static u32 parked_since, drive = 1;                    /* drive: which drive an answer belongs to, so a late one cannot count for the next */
#define PARKED_LONG (10u * 60u * 1000u)
static u32 paused_at;
static const u32 start_ms = 0;
static enum { IDLE, OPENING, PLAYING, FAILED } state;
static char why[200], note[160];                       /* note: what cannot be played of it, or that it is too much for the unit */
static int pic_w, pic_h;                               /* the shape of the picture, 0: not known yet */
static int live;                                       /* 1: the list still grows */
static volatile int want_sound = -1, sound_now;       /* which of its sounds the user chose, -1: none yet; the one that is heard */
static char language[8] = "lav";                       /* of the sound, where a channel has several: the one chosen last */
static struct { char name[8]; } sounds[TS_SOUNDS]; static int sounds_n;

/* ---- the pieces between loader and feeder ---- */
static struct { u8 *p; u32 n, epoch, at; int tag, first, last; } piece[PIECES];     /* first: does not follow the one before; last: it ends with it */
static u32 pc_in, pc_out, pc_bytes;

static int over(void *e) { return *(u32 *)e != epoch; }

static void fail(u32 e, const char *text)
{
  pl_take(mx);
  if (e == epoch) { state = FAILED; st_copy(why, sizeof why, text); pl_log("player: failed"); }
  pl_give(mx);
}

static void begin(void)                                /* under the lock */
{
  epoch++; why[0] = note[0] = 0; pic_w = pic_h = 0; live = 1; want_sound = -1; sound_now = 0; sounds_n = 0; too_slow = 0; state = OPENING;
  pcm_flush(epoch);
  pcm_run(!paused);
}

/* ---- the list of pieces ---- */
typedef struct {
  char url[HC_URL];                                    /* where it was in the end */
  st_buf text;
  struct { char *uri; u32 ms; int jump; } *seg;        /* jump: its times do not follow those before */
  int n, done;                                         /* done: nothing will be added */
  u32 seq, target;                                     /* the number of the first piece; ms */
} list;

static u32 seconds_ms(const char *s)                   /* "8.341667" */
{
  u32 v = 0, k = 1000;
  while (st_isdigit(*s) && v < 100000000u) v = v * 10 + (u32)(*s++ - '0') * 1000;
  if (*s == '.') for (s++; st_isdigit(*s) && k > 1; s++) { k /= 10; v += (u32)(*s - '0') * k; }
  return v;
}
static u32 whole(const char *s) { u32 v = 0; while (st_isdigit(*s)) v = v * 10 + (u32)(*s++ - '0'); return v; }
static char *line_end(char *l) { char *e = l; while (*e && *e != '\n' && *e != '\r') e++; while (*e == '\n' || *e == '\r') *e++ = 0; return e; }

static const char *said(const hc *c, u32 status)
{
  static char t[200];
  if (!status) st_fmt(t, sizeof t, "No connection: %s.", c->err);
  else if (status == 401 || status == 403) st_fmt(t, sizeof t, "The server refuses this channel (%u). The subscription may have ended, or it is in use elsewhere.", status);
  else if (status == 404 || status == 410) st_fmt(t, sizeof t, "This channel is not on the air now (%u).", status);
  else st_fmt(t, sizeof t, "The server cannot give this channel now (%u).", status);
  return t;
}

/* One of the qualities a channel offers: the largest the settings allow, else the smallest. Its line is left in *best */
static char *choose(char *text)
{
  static const u32 LINES[3] = { 576, 0, 1088 };
  u32 most = LINES[g_set.quality], best_h = 0, best_r = 0;
  char *l, *e, *best = 0;
  u32 h = 0, r = 0;
  int info = 0;
  for (l = text; *l; l = e) {
    e = line_end(l);
    if (st_starts(l, "#EXT-X-STREAM-INF:")) {
      const char *p = st_find(l, "RESOLUTION="), *b = st_find(l, "BANDWIDTH=");
      info = 1; h = 0; r = b ? whole(b + 10) : 0;
      if (p) { for (p += 11; st_isdigit(*p); p++) {} if (*p == 'x') h = whole(p + 1); }
      if (st_find(l, "hvc1") || st_find(l, "hev1")) h = 9999;      /* H.265: only if there is nothing else */
    } else if (*l && *l != '#' && info) {
      int fits = h <= most, fitted = best_h <= most;
      info = 0;
      if (!best || (fits && !fitted) || (fits == fitted && (fits ? h > best_h || (h == best_h && r > best_r) : h < best_h || (h == best_h && r < best_r)))) { best = l; best_h = h; best_r = r; }
    }
  }
  return best;
}

/* fetches the list, and of several qualities the one that is wanted. 0, or why not */
static const char *read_list(hc *c, const char *url, list *o)
{
  static char at[HC_URL], next[HC_URL];
  int deep;
  char *l, *e;
  u32 ms = 0;
  int jump = 0, sealed = 0, other = 0;
  st_copy(next, sizeof next, url);
  for (deep = 0; ; deep++) {
    char *v;
    st_buf b;
    sb_init(&b);
    if (hc_get(c, next, at, sizeof at)) { c->status = 0; return said(c, 0); }
    if (c->status != 200) { u32 s = c->status; hc_close(c); return said(c, s); }
    if (hc_body(c, &b, 2u << 20)) { sb_free(&b); hc_close(c); return "This channel is no list of pieces (HLS). Only that can be played."; }
    sb_free(&o->text); o->text = b;
    l = b.p;
    if ((u8)l[0] == 0xEF && (u8)l[1] == 0xBB && (u8)l[2] == 0xBF) l += 3;
    if (!st_starts(l, "#EXTM3U")) return "This channel is no list of pieces (HLS). Only that can be played.";
    if (!st_find(l, "#EXT-X-STREAM-INF:")) break;
    if (deep || !(v = choose(l)) || url_join(at, v, next, sizeof next)) return "The server gave nothing to play.";
  }
  st_copy(o->url, sizeof o->url, at);
  o->n = 0; o->done = 0; o->seq = 0; o->target = 10000;
  for (; *l; l = e) {
    e = line_end(l);
    if (st_starts(l, "#EXTINF:")) ms = seconds_ms(l + 8);
    else if (st_starts(l, "#EXT-X-MEDIA-SEQUENCE:")) o->seq = whole(l + 22);
    else if (st_starts(l, "#EXT-X-TARGETDURATION:")) o->target = seconds_ms(l + 22);
    else if (st_starts(l, "#EXT-X-DISCONTINUITY") && l[20] != '-') jump = 1;
    else if (st_starts(l, "#EXT-X-ENDLIST")) o->done = 1;
    else if (st_starts(l, "#EXT-X-KEY:")) sealed |= !st_find(l, "METHOD=NONE");
    else if (st_starts(l, "#EXT-X-MAP:")) other = 1;
    else if (*l && *l != '#' && o->n < SEGS) { o->seg[o->n].uri = l; o->seg[o->n].ms = ms ? ms : o->target; o->seg[o->n++].jump = jump; jump = 0; ms = 0; }
  }
  if (sealed) return "This channel is encrypted. That cannot be played here.";
  if (other) return "This channel comes in a form (fMP4) that cannot be played here.";
  if (o->target < 1000) o->target = 1000;
  if (o->target > 20000) o->target = 20000;            /* only says how often to ask */
  return 0;
}

/* ---- the loader ---- */
/* one piece. 0 ok; 1: the server does not have it (any more); -1 no luck this time */
static int fetch(hc *c, const char *url, u8 **out, u32 *len)
{
  static char at[HC_URL];
  u8 *b = 0;
  u32 cap = 0, n = 0;
  int r = -1;
  if (hc_get(c, url, at, sizeof at)) return -1;
  if (c->status != 200) { r = c->status >= 400 && c->status < 500 ? 1 : -1; pl_log("player: a piece: status %u", c->status); hc_close(c); return r; }
  for (;;) {
    int k;
    if (n == cap) {
      u32 more = c->length && c->length < PIECE_MOST ? c->length + 1 : cap ? cap * 2 : 262144;
      u8 *q2 = more > cap && more <= PIECE_MOST ? pl_alloc(more) : 0;
      if (!q2) { hc_close(c); r = 1; break; }
      if (n) memcpy(q2, b, n);
      pl_free(b); b = q2; cap = more;
    }
    k = hc_read(c, b + n, cap - n > 32768 ? 32768 : cap - n);
    if (k < 0) break;
    if (!k) { r = n ? 0 : -1; break; }
    n += (u32)k;
  }
  if (r) { pl_free(b); return r; }
  *out = b; *len = n;
  return 0;
}

/* waits for room; 0: the epoch is over */
static int hand_over(u32 e, u8 *p, u32 n, u32 at, int tag, int first, int last)
{
  for (;;) {
    pcm_now w;
    pcm_where(&w);
    pl_take(mx);
    if (e != epoch) { pl_give(mx); pl_free(p); return 0; }
    if (pc_in - pc_out < PIECES && pc_bytes + n <= PIECE_BYTES && (w.tag != tag || w.epoch != e || w.dry || at < w.ms + AHEAD)) {
      u32 i = pc_in % PIECES;
      piece[i].p = p; piece[i].n = n; piece[i].epoch = e; piece[i].at = at; piece[i].tag = tag; piece[i].first = first; piece[i].last = last;
      pc_bytes += n; pc_in++;
      pl_give(mx);
      return 1;
    }
    pl_give(mx);
    pl_sleep(50);
  }
}

static void nap(u32 ms, u32 *e) { u32 t = pl_ticks(); while (pl_ticks() - t < ms && !over(e)) pl_sleep(50); }

static void loader(void *unused)
{
  static hc c;
  static list o;
  static u32 e;
  static char url[HC_URL], from[URL_MOST];
  u32 done_epoch = 0;
  (void)unused;
  hc_init(&c, 15000, over, &e);
  o.seg = pl_alloc(SEGS * sizeof *o.seg);
  if (!o.seg) return;
  for (;;) {
    u32 next, clock = 0, read_at, news_at;
    int tag, first = 1, tries, slow = 0, given = 0;
    const char *r = 0;
    if (epoch == done_epoch) { pl_sleep(20); continue; }
    pl_take(mx);
    e = done_epoch = epoch; tag = q_i;
    if (state == IDLE || state == FAILED || tag >= q_n) tag = -1; else st_copy(from, sizeof from, q[tag].url);
    pl_give(mx);
    if (tag < 0) { hc_close(&c); continue; }
    for (tries = 0; ; tries++) {                       /* on the road the connection may be away for a while */
      r = read_list(&c, from, &o);
      if (!r && !o.n) r = "The server gave nothing to play.";
      if (!r || over(&e) || (c.status && c.status != 200 && tries >= 1) || (c.status == 200 && tries >= 2) || tries >= 6) break;
      nap(1000u * (u32)(tries + 1), &e);
    }
    if (over(&e)) continue;
    if (r) { fail(e, r); hc_close(&c); continue; }
    pl_take(mx);
    if (e == epoch) { state = PLAYING; live = !o.done; }
    pl_give(mx);
    read_at = news_at = pl_ticks();
    next = o.done || o.n <= BEHIND ? o.seq : o.seq + (u32)o.n - BEHIND;
    for (tries = 0; !over(&e); ) {
      u8 *p;
      u32 n, t;
      int i, k;
      if ((int)(next - o.seq) < 0 || (int)(next - o.seq) > o.n + 8) {      /* it has gone on without us, or counts anew */
        pl_log("player: on from the end of the list");
        next = o.done || o.n <= BEHIND ? o.seq : o.seq + (u32)o.n - BEHIND; first = 1;
      }
      i = (int)(next - o.seq);
      if (i >= o.n) {
        if (o.done) break;
        t = o.target / 2;
        if (pl_ticks() - read_at < t) { nap(t - (pl_ticks() - read_at), &e); if (over(&e)) break; }
        { u32 end = o.seq + (u32)o.n; r = read_list(&c, from, &o); read_at = pl_ticks(); if (r) o.n = 0, o.seq = next; else if (o.seq + (u32)o.n != end) news_at = read_at; }
        if (over(&e)) break;
        if (pl_ticks() - news_at > 90000) { fail(e, r ? r : "Nothing more comes from this channel."); break; }
        if (!r) { pl_take(mx); if (e == epoch) live = !o.done; pl_give(mx); }
        continue;
      }
      if (url_join(o.url, o.seg[i].uri, url, sizeof url)) { next++; first = 1; continue; }
      t = pl_ticks();
      k = fetch(&c, url, &p, &n);
      if (over(&e)) { if (!k) pl_free(p); break; }
      if (k) {
        tries++;
        if (k > 0 || tries >= 4) { next++; first = 1; }      /* this one is lost */
        if (pl_ticks() - news_at > 90000 || (o.done && tries > 20)) { fail(e, given ? "The connection to this channel is lost." : "The pieces of this channel cannot be fetched."); break; }
        nap(tries < 5 ? 500 : 2000, &e);
        if (!o.done) { r = read_list(&c, from, &o); read_at = pl_ticks(); if (r) { o.n = 0; o.seq = next; } }
        continue;
      }
      tries = 0; given = 1; news_at = pl_ticks();
      t = pl_ticks() - t;
      if (t > o.seg[i].ms) slow++; else if (slow) slow--;
      {
        static u32 pieces, bytes, took, length;
        pieces++; bytes += n >> 10; took += t; length += o.seg[i].ms;
        if (pieces >= 6) { pcm_now w; u32 wait; pcm_where(&w); pl_take(mx); wait = pc_bytes >> 10; pl_give(mx); pl_log("player: %u pieces, %u kB, fetched in %u ms, they last %u ms; %u ms of sound and %u kB wait", pieces, bytes, took, length, w.ahead, wait); pieces = bytes = took = length = 0; }
      }
      if (slow == 3) pl_log("player: the pieces come slower than they are played");
      { u32 ms = o.seg[i].ms; if (!hand_over(e, p, n, clock, tag, first || o.seg[i].jump, 0)) break; clock += ms; }
      first = 0; next++;
    }
    if (over(&e) || state == FAILED) continue;
    hand_over(e, 0, 0, 0, tag, 0, 2);
  }
}

/* ---- the feeder ---- */
static struct { u32 epoch, base, old, last, from; int tag, have_base, have_old; aac *dec; u32 a_pts, told, bad, w, h; int sar_w, sar_h, kinds; } fd;

/* A time of the stream as one of the channel. After a piece that does not follow the one before, and where the stream's times jump without a
 * word (a station that starts anew, or the stream's clock, which begins again after 26 hours), it goes on where it was. The rest of a sound or
 * picture from before such a jump may still come after the first of the new ones, so the old base stays good for it */
#define JUMP 5000
static int near_last(u32 t) { int off = (int)(t - fd.last); return off <= JUMP && off >= -JUMP; }
static u32 time_of(u32 pts)
{
  u32 t = pts - fd.base;
  if (fd.have_base && !near_last(t)) {
    if (fd.have_old && near_last(pts - fd.old)) return pts - fd.old;
    fd.old = fd.base; fd.have_old = 1; fd.have_base = 0;
    pl_log("player: the times of the stream jump");
  }
  if (!fd.have_base) { fd.have_base = 1; fd.base = pts - (fd.last ? fd.last + 40 : 0); }
  t = pts - fd.base;
  if ((int)(t - fd.last) > 0) fd.last = t;
  return t;
}
static void on_pcm(void *c, const short *p, int n)
{
  (void)c;
  int rate = aac_rate(fd.dec);
  if (rate < 100) return;
  pcm_put(fd.epoch, fd.tag, p, (u32)n, rate, fd.a_pts, fd.from);
  fd.a_pts += (u32)n * 10u / ((u32)rate / 100u);
}
static void on_audio(void *c, const u8 *p, u32 n, u32 pts)
{
  u32 t = time_of(pts);
  (void)c;
  if (fd.epoch != epoch) return;
  fd.a_pts = (int)t < 0 ? 0 : t;
  if (!fd.dec) return;
  { int bad = aac_push(fd.dec, p, n, on_pcm, 0); if (bad && fd.bad++ < 5) pl_log("player: sound: %s", aac_trouble(fd.dec)); }
}
static void silence(u32 t)                             /* takes the place of a sound that is not there, as the sound is the clock */
{
  static const short none[960 * 2];
  if (fd.told != fd.epoch) { fd.told = fd.epoch; fd.a_pts = t; }
  while ((int)(t - fd.a_pts) > 0 && fd.epoch == epoch) { if (!pcm_put(fd.epoch, fd.tag, none, 960, 48000, fd.a_pts, fd.from)) break; fd.a_pts += 20; }
}
static void on_video(void *c, const u8 *p, u32 n, u32 pts)
{
  u32 t = time_of(pts);
  sps_info s;
  ts *x = c;
  if (fd.epoch != epoch) return;
  if (sps_find(p, n, &s) && ((u32)s.w != fd.w || (u32)s.h != fd.h)) {
    fd.w = (u32)s.w; fd.h = (u32)s.h; fd.sar_w = s.sar_w; fd.sar_h = s.sar_h;
    pl_log("player: pictures of %dx%d, profile %d, level %d, %d reference(s)%s", s.w, s.h, s.profile, s.level, s.refs, s.interlaced ? ", may be interlaced" : "");
  }
  if (fd.w) {
    pl_take(mx);
    if (fd.epoch == epoch) { pic_w = (int)fd.w * (fd.sar_w ? fd.sar_w : 1); pic_h = (int)fd.h * (fd.sar_h ? fd.sar_h : 1); }
    pl_give(mx);
  }
  if ((int)t < 0) t = 0;
  if (pictures == PIC_OK && fd.w) vq_put(fd.epoch, p, n, t, (int)fd.w, (int)fd.h);
  if (x->known && x->apid < 0) silence(t);
}
/* what the table of the stream says is in it */
static void on_known(void *c)
{
  ts *x = c;
  int i, kinds = x->vkind << 16 | x->akind << 8 | x->sounds;
  pl_take(mx);
  if (fd.epoch == epoch && kinds != fd.kinds) {
    fd.kinds = kinds;
    pl_log("player: stream kinds: picture %x, sound %x, %d sound(s)", x->vkind, x->akind, x->sounds);
    sounds_n = x->sounds; sound_now = x->chosen;
    for (i = 0; i < x->sounds; i++) st_copy(sounds[i].name, sizeof sounds[i].name, x->lang[i]);
    note[0] = 0;
    if (x->vpid < 0 && x->vkind) st_copy(note, sizeof note, x->vkind == 0x24 ? "The picture of this channel is H.265, which cannot be shown here." : "The picture of this channel is in a form that cannot be shown here.");
    else if (x->apid < 0 && x->akind) st_copy(note, sizeof note, "The sound of this channel is in a form that cannot be played here.");
    if (x->vpid < 0 && x->apid < 0) { state = FAILED; st_copy(why, sizeof why, note[0] ? note : "There is neither picture nor sound in this channel."); }
  }
  pl_give(mx);
}

static void feeder(void *unused)
{
  static ts t;
  (void)unused;
  ts_init(&t);
  t.video = on_video; t.audio = on_audio; t.table = on_known; t.ctx = &t;
  fd.dec = pl_alloc((u32)aac_size());
  if (fd.dec) aac_init(fd.dec); else pl_log("player: no memory for the sound");
  for (;;) {
    u8 *p = 0;
    u32 n = 0, i;
    int first = 0, last = 0;
    pl_take(mx);
    while (pc_in != pc_out && !p) {
      i = pc_out++ % PIECES;
      p = piece[i].p; n = piece[i].n; first = piece[i].first; last = piece[i].last;
      pc_bytes -= n;
      if (piece[i].epoch != epoch) { pl_free(p); p = 0; last = 0; continue; }
      if (!p) { fd.epoch = piece[i].epoch; break; }
      if (first || piece[i].tag != fd.tag || piece[i].epoch != fd.epoch) { fd.have_base = fd.have_old = 0; if (piece[i].epoch != fd.epoch) fd.last = 0; ts_reset(&t); if (fd.dec && first) aac_reset(fd.dec); fd.from = first ? start_ms : 0; if (first && piece[i].epoch != fd.epoch) { fd.w = 0; fd.kinds = -1; } }
      fd.epoch = piece[i].epoch; fd.tag = piece[i].tag;
    }
    pl_give(mx);
    if (p) { pl_take(mx); t.want = want_sound; st_copy(t.prefer, sizeof t.prefer, language); pl_give(mx); ts_push(&t, p, n); pl_free(p); }
    else if (last == 2) pcm_end(fd.epoch);
    else pl_sleep(15);
  }
}

/* ---- what has to happen by itself ---- */
static void watcher(void *unused)
{
  u32 told_dry = 0, dry_n = 0;
  int was_dry = 0;
  (void)unused;
  for (;;) {
    pcm_now w;
    pcm_where(&w);
    pl_take(mx);
    if (state == PLAYING && w.epoch == epoch && w.over) { epoch++; state = IDLE; pcm_flush(epoch); }      /* a recording has ended */
    if (state == PLAYING && w.epoch == epoch && w.begun && w.dry && !was_dry) { if (told_dry != epoch) { told_dry = epoch; dry_n = 0; } pl_log("player: nothing more to play at the moment, time %u", ++dry_n); }
    was_dry = w.dry && w.begun;
    if (too_slow && state == PLAYING) { too_slow = 0; if (!note[0]) st_copy(note, sizeof note, "The picture of this channel is too much for this unit. Look for one without HD."); }
    pl_give(mx);
    pl_sleep(200);
  }
}

void player_start(void)
{
  char *t;
  mx = pl_mutex_new(); car_mx = pl_mutex_new();
  if ((t = store_read("sound.txt")) != 0) { store_get(t, "language", language, sizeof language); pl_free(t); }
  q = pl_alloc(QUEUE * sizeof *q);
  pcm_start();
  pl_thread_at(loader, 0, 250);
  pl_thread_at(feeder, 0, 247);
  pl_thread(watcher, 0);
}

const char *player_play(u32 k, u32 serial, const char *group, const char *words)
{
  const char *e;
  channel *t = pl_alloc(QUEUE * sizeof *t), *old;
  int n, at = 0;
  if (!t) return "Not enough memory.";
  n = tv_queue(k, serial, group, words, t, QUEUE, &at, &e);
  if (!n) { pl_free(t); return e ? e : "There is nothing to play."; }
  pl_take(mx);
  old = q; q = t; q_n = n; q_i = at; paused = 0; lost_ours = 0;
  begin();
  pl_give(mx);
  pl_free(old);
  pl_log("player: starts, %d in the list", n);
  return 0;
}

const char *player_act(const char *what)
{
  if (st_eq(what, "dare")) { dared = 1; return 0; }
  pl_take(mx);
  if (state == IDLE) { pl_give(mx); return 0; }
  if (st_eq(what, "toggle")) what = paused || state == FAILED ? "resume" : "pause";
  if (st_eq(what, "pause")) { if (!paused) paused_at = pl_ticks(); paused = 1; lost_ours = 0; pcm_run(0); }
  else if (st_eq(what, "resume")) {
    int late = paused && live && pl_ticks() - paused_at > 25000;      /* what was on then is gone: on with what is on now */
    paused = 0; lost_ours = 0;
    if (state == FAILED || late) begin();
    pcm_run(1);
  }
  else if (st_eq(what, "again")) { paused = 0; begin(); }
  else if (st_eq(what, "stop")) { epoch++; state = IDLE; paused = 0; pcm_flush(epoch); }
  else if (q_n && (st_eq(what, "next") || st_eq(what, "prev"))) { q_i = (q_i + (what[0] == 'n' ? 1 : q_n - 1)) % q_n; paused = 0; lost_ours = 0; begin(); }
  pl_give(mx);
  return 0;
}

const char *player_stream(int audio)
{
  char l[8];
  st_buf b;
  pl_take(mx);
  l[0] = 0;
  if (audio < 0 || audio >= sounds_n) audio = -1;
  else { want_sound = audio; st_copy(l, sizeof l, sounds[audio].name); if (l[0]) st_copy(language, sizeof language, l); }
  pl_give(mx);
  if (audio < 0) return "There is no such sound.";
  if (l[0]) { sb_init(&b); sb_fmt(&b, "language %s\n", l); store_write("sound.txt", &b); sb_free(&b); }
  return 0;
}

/* ---- the unit's side ---- */
void player_pictures(int s) { if (pictures != s) pl_log("player: pictures: %s", s == PIC_OK ? "can be shown" : s == PIC_NONE ? "not on this unit" : s == PIC_BAD ? "the decoder has failed" : "the decoder is left alone after a bad end"); pictures = s; }
static void car_take(void) { if (car_mx) pl_take(car_mx); }      /* the car may speak before player_start */
static void car_give(void) { if (car_mx) pl_give(car_mx); }
static void stood(u32 t) { if (parked_ == 1 && !stood_long && t - parked_since >= PARKED_LONG) stood_long = 1; }  /* seen often, so the clock's wrap does not hide it */
void player_parked(int p)
{
  int asks = 0;
  car_take();
  stood(pl_ticks());
  if (p && parked_ != 1) { parked_since = pl_ticks(); stood_long = 0; }
  if (!p && parked_ == 1 && stood_long) { drive++; asks = passenger; passenger = 0; }
  parked_ = p;
  car_give();
  if (asks) pl_log("player: the car stood a long time: it asks again who watches");
}
#ifndef ST_IHU
void player_stood_long(void) { car_take(); parked_since = pl_ticks() - PARKED_LONG; car_give(); }    /* for the tests */
#endif
const char *player_passenger(u32 d)
{
  int now, late;
  car_take();
  late = d != drive;
  now = parked_ == 0 && !late && !passenger;
  if (now) passenger = 1;
  car_give();
  if (now) pl_log("player: not the driver: pictures also while driving, for this drive");
  return late ? "The car has stood a long time: please say it again." : 0;
}
void player_sound(int o)
{
  int again = 0;
  if (!mx || o == ours) return;
  if (o < 0) o = 0;
  ours = o;
  pl_take(mx);
  if (!o && state != IDLE && !paused) { paused = 1; paused_at = pl_ticks(); lost_ours = 1; pcm_run(0); pl_log("player: another source has the sound: paused"); }
  else if (o && lost_ours) { again = 1; pl_log("player: the sound is back: goes on"); }
  pl_give(mx);
  if (again) player_act("resume");
}
int player_wants_sound(void) { return (state == PLAYING || state == OPENING) && !paused; }
void player_slow(void) { too_slow = 1; }
int player_dared(void) { int d = dared; dared = 0; return d; }
int player_picture_on(void) { return state == PLAYING && player_is_parked() && pictures == PIC_OK && pic_w > 0; }
static int may_show(void) { stood(pl_ticks()); return !g_set.stands || parked_ != 0 || passenger; }     /* under car_mx */
int player_is_parked(void)
{
  int r;
  car_take(); r = may_show(); car_give();
  return r;
}
int player_is_film(void) { return state == PLAYING; }
void player_showing(player_now *n)
{
  memset(n, 0, sizeof *n);
  if (!mx) return;
  pl_take(mx);
  if (state != IDLE && q_i < q_n) { n->kind = 1; st_copy(n->title, sizeof n->title, q[q_i].n); st_copy(n->group, sizeof n->group, q[q_i].g); }
  pl_give(mx);
}

/* ---- for the screens ---- */
void player_json(st_buf *b)
{
  pcm_now w;
  int i, car, view;
  u32 d;
  if (!mx) { sb_str(b, "null"); return; }
  car_take(); view = may_show(); car = parked_; d = drive; car_give();      /* one look, so the answer goes with the drive it was asked in */
  pl_take(mx);
  if (state == IDLE || q_i >= q_n) { pl_give(mx); sb_str(b, "null"); return; }
  pcm_where(&w);
  sb_fmt(b, "{\"state\":\"%s\",\"why\":", state == FAILED ? "failed" : paused ? "paused" : state == OPENING || w.epoch != epoch || !w.begun || w.dry ? "loading" : "playing"); sb_json(b, why); sb_str(b, ",\"note\":"); sb_json(b, note);
  sb_fmt(b, ",\"ms\":%u,\"live\":%s,\"at\":%d,\"count\":%d,\"pictures\":%d,\"car\":\"%s\",\"view\":%s,\"drive\":%u,\"w\":%d,\"h\":%d,\"lost\":%s,\"n\":", w.epoch == epoch && w.begun ? w.ms : 0, live ? "true" : "false", q_i, q_n, pictures,
         car < 0 ? "unknown" : car ? "parked" : "driving", view ? "true" : "false", d, pic_w, pic_h, lost_ours ? "true" : "false");
  sb_json(b, q[q_i].n); sb_str(b, ",\"g\":"); sb_json(b, q[q_i].g);
  sb_fmt(b, ",\"sound\":%d,\"sounds\":[", want_sound >= 0 ? want_sound : sound_now);
  for (i = 0; i < sounds_n; i++) { if (i) sb_str(b, ","); sb_json(b, sounds[i].name); }
  sb_str(b, "]}");
  pl_give(mx);
}
