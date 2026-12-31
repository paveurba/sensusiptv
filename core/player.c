/* player.c - plays a title of the server, and what comes after it.
 *
 * The server makes what the unit can play: H.264 of at most 854x480 (the screen is 748 points wide) and AAC with two channels at 48 kHz, in
 * pieces of a few seconds (HLS). Subtitles are drawn into the picture there. A piece is fetched whole and once more if the connection breaks,
 * which is what makes this work on the road.
 *
 *   [loader: asks the server, fetches pieces] -> pieces -> [feeder: takes them apart, decodes the sound] -> flow.c -> the unit
 *   [reporter: tells the server where we are, every 10 s and at each change]
 *
 * Each start and each jump begins a new epoch: whatever belongs to an older one is dropped wherever it is. Songs follow each other within one
 * epoch, the next one is fetched while the last still plays, so there is no gap between them.
 *
 * The picture is only for when the car stands: until the car says that the driver may use everything there is none, and the sound goes on. */
#include "app.h"
#include "platform/platform.h"
#include "media/aac.h"
#include "media/flow.h"
#include "media/ts.h"

#define QUEUE 600
#define PIECES 24
#define PIECE_BYTES (14u << 20)                        /* waiting, all together */
#define PIECE_MOST (12u << 20)
#define AHEAD 75000u                                   /* ms that are fetched ahead of what is heard */
#define SEGS 6000

typedef struct { char id[16], n[120], p[100], g[100], img[120], art[120]; u32 dur, at; short i, pi; u8 kind; } title;      /* kind 1 video, 2 music; at: where it was left */
typedef struct { u32 id; char name[60]; u8 kind, on; } stream;
typedef struct { u32 from, to; u8 what; } span;        /* 1 intro, 2 credits */

static pl_mutex mx;
static title *q; static int q_n, q_i;
static int repeat, shuffled;
static volatile u32 epoch;                             /* grows with each start, jump and stop */
static volatile int paused, parked_ = -1, pictures = PIC_NONE, dared, ours, lost_ours, too_slow;
static u32 start_ms;                                   /* of this epoch */
static int epoch_whole;                                /* 1: a title begins, 0: a jump within the one that is open */
static enum { IDLE, OPENING, PLAYING, FAILED } state;
static char why[200], note[120];                       /* note: what is different from what was asked for */
static volatile int anew;                              /* 1: somebody has just chosen this title, its sound or subtitles: all is tried from the start */
static char made_of[120];                              /* the kinds of its streams, for the log when the server cannot start it */
static int level;                                      /* the quality now, 1 to 3 */
static int small;                                      /* 1: this unit has shown that it cannot decode more than the smallest pictures */
static u32 dry_n, dry_at;                              /* how often it ran out, for the automatic quality */
static stream st[40]; static int st_n; static u32 part_id;
static span spans[8]; static int span_n;
static int pic_w, pic_h;                               /* the shape of the picture, 0: not known yet */
static u32 dur_now;

/* ---- the pieces between loader and feeder ---- */
static struct { u8 *p; u32 n, epoch, at; int tag, first, last; } piece[PIECES];     /* first: does not follow the one before; last: the title ends with it */
static u32 pc_in, pc_out, pc_bytes;

static int over(void *e) { return *(u32 *)e != epoch; }

static void fail(u32 e, const char *text)
{
  pl_take(mx);
  if (e == epoch) { state = FAILED; st_copy(why, sizeof why, text); pl_log("player: failed"); }
  pl_give(mx);
}

static void begin(u32 ms, int whole)                   /* under the lock */
{
  epoch++; start_ms = ms; epoch_whole = whole; why[0] = 0;
  if (whole) { anew = 1; note[0] = 0; st_n = span_n = 0; part_id = 0; pic_w = pic_h = 0; dur_now = q_i < q_n ? q[q_i].dur : 0; state = OPENING; }
  else if (state == FAILED) { state = OPENING; epoch_whole = 1; }
  pcm_flush(epoch);
  pcm_run(!paused);
}

static int subs_on(void) { int k, on = 0; pl_take(mx); for (k = 0; k < st_n; k++) on |= st[k].kind == 3 && st[k].on; pl_give(mx); return on; }

/* ---- asking for a title ---- */
#define KIND(k) ((k) == 2 ? "music" : "video")
typedef struct { char session[40], base[400], id[16]; int lesser, kind, segs, done; u32 *at; u32 total; } opened;      /* at: where each piece begins, in ms */

static void new_session(char *to)
{
  u8 r[12];
  pl_random(r, 12);
  st_hex(to, r, 12);
}

static void lines_for(char *to, u32 cap, const char *session, int kind)
{
  st_fmt(to, cap, "X-Plex-Session-Identifier: %s\r\nX-Plex-Client-Profile-Name: generic\r\nX-Plex-Client-Profile-Extra: %s\r\n", session, kind == 2
    ? "add-transcode-target(type=musicProfile&context=streaming&protocol=hls&container=mpegts&audioCodec=aac&replace=true)"
      "+add-limitation(scope=musicCodec&scopeName=aac&type=upperBound&name=audio.channels&value=2&isRequired=true)"
      "+add-limitation(scope=musicCodec&scopeName=aac&type=match&name=audio.samplingRate&value=48000&isRequired=true)"
    : "add-transcode-target(type=videoProfile&context=streaming&protocol=hls&container=mpegts&videoCodec=h264&audioCodec=aac&replace=true)"
      "+add-limitation(scope=videoCodec&scopeName=h264&type=upperBound&name=video.level&value=40&isRequired=true)"
      "+add-limitation(scope=videoCodec&scopeName=h264&type=upperBound&name=video.bitDepth&value=8&isRequired=true)"
      "+add-limitation(scope=videoAudioCodec&scopeName=aac&type=upperBound&name=audio.channels&value=2&isRequired=true)"
      "+add-limitation(scope=videoAudioCodec&scopeName=aac&type=match&name=audio.samplingRate&value=48000&isRequired=true)");
}

static void query_for(st_buf *b, const char *what, const opened *o, u32 ms, int lv)
{
  static const struct { const char *size; int rate; } V[4] = { { "", 0 }, { "640x360", 700 }, { "854x480", 1500 }, { "854x480", 3000 } };
  sb_fmt(b, "/%s/:/transcode/universal/%s?path=%%2Flibrary%%2Fmetadata%%2F%s&mediaIndex=0&partIndex=0&protocol=hls&hasMDE=1&fastSeek=1&directPlay=0&directStream=%d&directStreamAudio=%d", KIND(o->kind), what, o->id, o->lesser == 3, o->lesser == 3);
  sb_fmt(b, "&location=%s&session=%s&transcodeSessionId=%s&offset=%u", "wan", o->session, o->session, ms / 1000);
  if (o->kind == 2) sb_fmt(b, "&musicBitrate=%d&secondsPerSegment=5", lv == 1 ? 96 : lv == 2 ? 192 : 256);
  else sb_fmt(b, "&videoResolution=%s&maxVideoBitrate=%d&videoBitrate=%d&videoQuality=75&subtitles=%s&subtitleSize=%d&audioChannelCount=2&autoAdjustQuality=0&secondsPerSegment=4", V[lv].size, V[lv].rate, V[lv].rate, o->lesser >= 2 ? "none" : "burn", g_set.subs);
}

/* title: its length, streams and the places that can be skipped */
static const char *read_title(hc *c, u32 e, int tag, const char *id)
{
  char p[120];
  st_buf b;
  js_arena a;
  js_node *j, *m, *f, *s;
  u32 r;
  sb_init(&b);
  st_fmt(p, sizeof p, "/library/metadata/%s?includeMarkers=1&skipRefresh=1", id);
  r = pm_ask(c, "GET", p, 0, &b, 2u << 20);
  if (r != 200) { sb_free(&b); return pm_why(c, r); }
  j = js_parse(b.p, b.len, &a);
  m = js_get(js_get(j, "MediaContainer"), "Metadata"); m = m ? m->child : 0;
  if (!m) { if (j) js_free(&a); sb_free(&b); return "That is not on your server any more."; }
  pl_take(mx);
  if (e == epoch) {
    u32 d = js_num(m, "duration", 0);
    st_n = span_n = 0; part_id = 0; made_of[0] = 0;
    if (tag < q_n && d) { q[tag].dur = d; if (tag == q_i) dur_now = d; }
    f = js_get(m, "Media"); f = f ? f->child : 0;
    st_fmt(made_of, sizeof made_of, "%s, %s %ux%u", js_str(f, "container", "?"), js_str(f, "videoCodec", "-"), js_num(f, "width", 0), js_num(f, "height", 0));
    f = js_get(f, "Part"); f = f ? f->child : 0;
    part_id = js_num(f, "id", 0);
    for (s = js_get(f, "Stream"), s = s ? s->child : 0; s && st_n < 40; s = s->next) {
      u32 k = js_num(s, "streamType", 0);
      if (k != 2 && k != 3) continue;
      st[st_n].id = js_num(s, "id", 0); st[st_n].kind = (u8)k; st[st_n].on = (u8)js_bool(s, "selected", 0);
      if (st[st_n].on) { st_cat(made_of, sizeof made_of, k == 2 ? ", sound " : ", subtitles "); st_cat(made_of, sizeof made_of, js_str(s, "codec", "?")); if (js_str(s, "key", "")[0]) st_cat(made_of, sizeof made_of, " (a file of their own)"); }
      st_copy(st[st_n].name, sizeof st[0].name, js_str(s, "displayTitle", "")); st_n++;
    }
    for (s = js_get(m, "Marker"), s = s ? s->child : 0; s && span_n < 8; s = s->next) {
      const char *t = js_str(s, "type", "");
      int w = st_eq(t, "intro") ? 1 : st_eq(t, "credits") ? 2 : 0;
      if (!w) continue;
      spans[span_n].from = js_num(s, "startTimeOffset", 0); spans[span_n].to = js_num(s, "endTimeOffset", 0); spans[span_n].what = (u8)w; span_n++;
    }
  }
  pl_give(mx);
  js_free(&a); sb_free(&b);
  return 0;
}

static u32 seconds_ms(const char *s)                   /* "8.341667" */
{
  u32 v = 0, k = 1000;
  while (st_isdigit(*s)) v = v * 10 + (u32)(*s++ - '0') * 1000;
  if (*s == '.') for (s++; st_isdigit(*s) && k > 1; s++) { k /= 10; v += (u32)(*s - '0') * k; }
  return v;
}

static const char *read_index(hc *c, opened *o, const char *head)     /* the list of pieces; again when it was not finished yet */
{
  st_buf b;
  char *l, *e;
  u32 ms = 0, len = 0, r;
  char p[440];
  sb_init(&b);
  st_fmt(p, sizeof p, "%sindex.m3u8", o->base);
  r = pm_ask(c, "GET", p, head, &b, 1u << 20);
  if (r != 200) { sb_free(&b); return pm_why(c, r); }
  o->segs = 0; o->done = 0;
  for (l = b.p; l && *l; l = e) {
    for (e = l; *e && *e != '\n' && *e != '\r'; e++) {}
    while (*e == '\n' || *e == '\r') *e++ = 0;
    if (st_starts(l, "#EXTINF:")) len = seconds_ms(l + 8);
    else if (st_starts(l, "#EXT-X-ENDLIST")) o->done = 1;
    else if (*l && *l != '#' && o->segs < SEGS) { o->at[o->segs++] = ms; ms += len; }
  }
  o->total = ms;
  sb_free(&b);
  return o->segs ? 0 : "Your server gave nothing to play.";
}

static const char *open_once(hc *c, u32 e, int tag, opened *o, u32 ms, int lv)
{
  static char said[200];
  char head[1300], *l;
  st_buf p, b;
  js_arena a;
  js_node *j;
  const char *r;
  u32 s;
  new_session(o->session);
  lines_for(head, sizeof head, o->session, o->kind);
  if ((r = read_title(c, e, tag, o->id)) != 0) return r;
  sb_init(&p); sb_init(&b);
  query_for(&p, "decision", o, ms, lv);
  s = p.failed ? 0 : pm_ask(c, "GET", p.p, head, &b, 2u << 20);
  sb_free(&p);
  if (s != 200) { sb_free(&b); return pm_why(c, s); }
  j = js_parse(b.p, b.len, &a);
  if (j) {
    js_node *m = js_get(j, "MediaContainer");
    u32 g = js_num(m, "generalDecisionCode", 1000), t = js_num(m, "transcodeDecisionCode", 1000);
    pl_log("player: the server's decision: %u, %u", g, t);
    if (g >= 2000) { st_fmt(said, sizeof said, "Your server cannot play this: %s", js_str(m, "transcodeDecisionText", js_str(m, "generalDecisionText", "no reason given"))); js_free(&a); sb_free(&b); return said; }
    js_free(&a);
  }
  sb_free(&b);
  query_for(&p, "start.m3u8", o, ms, lv);
  s = p.failed ? 0 : pm_ask(c, "GET", p.p, head, &b, 65536);
  sb_free(&p);
  if (s != 200) { sb_free(&b); return pm_why(c, s); }
  o->base[0] = 0;
  for (l = b.p; l && *l; ) {                           /* its first line that is no comment is the address of the list */
    char *n = l;
    while (*n && *n != '\n' && *n != '\r') n++;
    if (*l != '#' && n != l) {
      char *cut;
      *n = 0;
      for (cut = n; cut > l && cut[-1] != '/'; cut--) {}
      *cut = 0;
      if (*l == '/') st_copy(o->base, sizeof o->base, l); else st_fmt(o->base, sizeof o->base, "/%s/:/transcode/universal/%s", KIND(o->kind), l);
      break;
    }
    while (*n == '\n' || *n == '\r') n++;
    l = n;
  }
  sb_free(&b);
  if (!o->base[0]) return "Your server gave nothing to play.";
  return read_index(c, o, head);
}

static void close_title(hc *c, opened *o);
/* A server may agree to a title and then answer 500 when it is to start converting it. Then: the same once more, without the subtitles, and
 * with what the unit can play as it is taken over unconverted. What worked is kept until something else is chosen. */
static const char *open_title(hc *c, u32 e, int tag, opened *o, u32 ms, int lv)
{
  const char *r;
  int k;
  if (anew) { anew = 0; o->lesser = 0; }
  for (;;) {
    r = open_once(c, e, tag, o, ms, lv);
    if (!r || c->status < 500 || c->status == 503 || o->lesser >= 3 || o->kind == 2 || over(&e)) break;
    if (!o->lesser) { pl_take(mx); pl_log("player: the server cannot start it: %s", made_of); pl_give(mx); }
    o->lesser += o->lesser == 1 && !subs_on() ? 2 : 1;
    pl_log("player: %s", o->lesser == 1 ? "once more" : o->lesser == 2 ? "without the subtitles" : "unconverted where possible");
    close_title(c, o);
    for (k = 0; k < 10 && !over(&e); k++) pl_sleep(100);
    if (over(&e)) break;
  }
  if (r && c->status >= 500 && c->status != 503) { o->lesser = 0; r = "Your server cannot start converting this. Its own log (Settings, Troubleshooting) says why."; }
  if (!r && o->lesser) pl_log("player: that way it works");
  if (!r && o->lesser >= 2 && subs_on()) { pl_take(mx); if (e == epoch) st_copy(note, sizeof note, "Without subtitles: your server cannot put them into the picture"); pl_give(mx); }
  return r;
}

static void close_title(hc *c, opened *o)
{
  char p[200];
  if (!o->session[0]) return;
  st_fmt(p, sizeof p, "/%s/:/transcode/universal/stop?session=%s&transcodeSessionId=%s", KIND(o->kind), o->session, o->session);
  pm_ask(c, "GET", p, 0, 0, 65536);
  o->session[0] = 0;
}

/* ---- the loader ---- */
/* one piece. 0 ok; 1: the server does not know it any more; -1 no luck this time */
static int fetch(hc *c, const opened *o, int i, u8 **out, u32 *len, const char *head)
{
  char p[460], all[1700];
  u8 *b = 0;
  u32 cap = 0, n = 0;
  int r = -1;
  st_fmt(p, sizeof p, "%s%05d.ts", o->base, i);
  if (pm_to(c, all, sizeof all)) return -1;
  st_cat(all, sizeof all, head);
  if (hc_request(c, "GET", p, all)) { if (c->no_way && !over(c->ctx)) pm_lost(); return -1; }
  if (c->status != 200) { r = c->status == 404 || c->status == 410 || c->status == 400 ? 1 : -1; pl_log("player: a piece: status %u", c->status); hc_close(c); return r; }
  for (;;) {
    int k;
    if (n == cap) {
      u32 more = c->length && c->length < PIECE_MOST ? c->length + 1 : cap ? cap * 2 : 262144;
      u8 *q2 = more > cap && more <= PIECE_MOST ? pl_alloc(more) : 0;
      if (!q2) { hc_close(c); break; }
      if (n) memcpy(q2, b, n);
      pl_free(b); b = q2; cap = more;
    }
    k = hc_read(c, b + n, cap - n > 32768 ? 32768 : cap - n);
    if (k < 0) break;
    if (!k) { r = 0; break; }
    n += (u32)k;
  }
  if (r) { pl_free(b); return r; }
  *out = b; *len = n;
  return 0;
}

static int hand_over(u32 e, u8 *p, u32 n, u32 at, int tag, int first, int last)      /* waits for room; 0: the epoch is over */
{
  for (;;) {
    pcm_now w;
    pcm_where(&w);
    pl_take(mx);
    if (e != epoch) { pl_give(mx); pl_free(p); return 0; }
    if (pc_in - pc_out < PIECES && pc_bytes + n <= PIECE_BYTES && (w.tag != tag || w.epoch != e || at < w.ms + AHEAD)) {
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

static int next_of(int i) { return repeat == 2 ? i : i + 1 < q_n ? i + 1 : repeat == 1 && q_n ? 0 : -1; }

static void loader(void *unused)
{
  static hc c;
  static opened o;
  static u32 e;
  static char head[1300];
  u32 done_epoch = 0;
  (void)unused;
  hc_init(&c, 15000, over, &e);
  o.at = pl_alloc(SEGS * 4);
  if (!o.at) return;
  for (;;) {
    u32 ms, slow = 0;
    int tag, whole, i, first = 1, tries = 0, lv, reopen = 0;
    if (epoch == done_epoch) { pl_sleep(20); continue; }
    pl_take(mx);
    e = done_epoch = epoch; ms = start_ms; whole = epoch_whole; tag = q_i; lv = level;
    if (state == IDLE || state == FAILED) tag = -1;
    pl_give(mx);
    if (tag < 0) { close_title(&c, &o); hc_close(&c); continue; }
next_title:
    if (whole || !o.session[0]) {
      const char *r;
      close_title(&c, &o);
      pl_take(mx);
      if (e != epoch || tag >= q_n) { pl_give(mx); continue; }
      st_copy(o.id, sizeof o.id, q[tag].id); o.kind = q[tag].kind;
      pl_give(mx);
      for (tries = 0; ; tries++) {                     /* on the road the connection may be away for a while */
        r = open_title(&c, e, tag, &o, ms, lv);
        if (!r || over(&e)) break;
        if (c.status || tries >= 8) break;
        close_title(&c, &o);
        for (i = 0; i < 20 * (tries < 4 ? tries + 1 : 5) && !over(&e); i++) pl_sleep(100);
      }
      if (over(&e)) continue;
      if (r) { if (first) fail(e, r); else pcm_end(e); continue; }
      pl_take(mx);
      if (e == epoch) state = PLAYING;
      pl_give(mx);
    }
    lines_for(head, sizeof head, o.session, o.kind);
    if (o.total > 1000 && ms >= o.total) ms = o.total - 1000;
    for (i = 0; i + 1 < o.segs && o.at[i + 1] <= ms; i++) {}
    for (tries = 0; !over(&e); ) {
      u8 *p;
      u32 n, t = pl_ticks();
      int r, last;
      if (i >= o.segs) {
        if (o.done) break;
        pl_sleep(1000);                                /* the server is still writing the list */
        if (read_index(&c, &o, head) && ++tries > 30) break;
        continue;
      }
      r = fetch(&c, &o, i, &p, &n, head);
      if (over(&e)) { if (!r) pl_free(p); break; }
      if (r) {
        if (r > 0 && reopen < 3) {                     /* after a long pause the server has cleared it away: opened anew at the same place */
          reopen++; ms = o.at[i]; whole = 1;
          pl_log("player: the server has closed it, once more");
          o.session[0] = 0;
          goto next_title;
        }
        if (++tries > 40) { fail(e, "The connection to your server is lost."); break; }
        for (r = 0; r < (tries < 5 ? 5 : 30) && !over(&e); r++) pl_sleep(100);
        continue;
      }
      tries = 0;
      last = o.done && i + 1 == o.segs;
      t = pl_ticks() - t;
      { u32 len = (last ? o.total : o.at[i + 1]) - o.at[i]; if (t > len && len) slow++; else if (slow) slow--; }
      if (slow == 3) pl_log("player: the pieces come slower than they are played");
      if (!hand_over(e, p, n, o.at[i], tag, first, last)) break;
      first = 0; i++; reopen = 0;
    }
    if (over(&e) || state == FAILED) continue;
    /* all of it is fetched. Music goes on into the next song, so that there is no gap; a film's successor is opened when it is over */
    pl_take(mx);
    i = q_n && tag < q_n && q[tag].kind == 2 ? next_of(tag) : -1;
    if (i >= 0 && q[i].kind != 2) i = -1;
    pl_give(mx);
    if (i < 0) { hand_over(e, 0, 0, 0, tag, 0, 2); continue; }
    tag = i; ms = 0; whole = 1; first = 0; anew = 1;
    { pcm_now w; do { pcm_where(&w); if (over(&e)) break; pl_sleep(100); } while (w.ahead > 3500 && pc_in != pc_out); }      /* not hours ahead */
    if (!over(&e)) goto next_title;
  }
}

/* ---- the feeder ---- */
static struct { u32 epoch, base, at, from; int tag, have_base, apid; aac *dec; int rate; u32 a_pts, told, bad, w, h; int sar_w, sar_h; } fd;

/* a time of the stream as one of the title: the first of a piece that does not follow another is where that piece begins */
static u32 time_of(u32 pts)
{
  if (!fd.have_base) { fd.have_base = 1; fd.base = pts - fd.at; }
  return pts - fd.base;
}
static void on_pcm(void *c, const short *p, int n)
{
  (void)c;
  int rate = aac_rate(fd.dec);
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
static void on_video(void *c, const u8 *p, u32 n, u32 pts)
{
  u32 t = time_of(pts);
  sps_info s;
  ts *x = c;
  if (fd.epoch != epoch) return;
  if (sps_find(p, n, &s) && ((u32)s.w != fd.w || (u32)s.h != fd.h)) {
    fd.w = (u32)s.w; fd.h = (u32)s.h; fd.sar_w = s.sar_w; fd.sar_h = s.sar_h;
    pl_log("player: pictures of %dx%d, profile %d, level %d, %d reference(s)%s", s.w, s.h, s.profile, s.level, s.refs, s.interlaced ? ", interlaced" : "");
  }
  if (fd.w) {
    pl_take(mx);
    if (fd.epoch == epoch) { pic_w = (int)fd.w * (fd.sar_w ? fd.sar_w : 1); pic_h = (int)fd.h * (fd.sar_h ? fd.sar_h : 1); }
    pl_give(mx);
  }
  if ((int)t < 0) t = 0;
  if (pictures == PIC_OK && fd.w) vq_put(fd.epoch, p, n, t, (int)fd.w, (int)fd.h);
  if (x->known && x->apid < 0) {                       /* a film without sound: silence takes its place, as the sound is the clock */
    static const short none[960 * 2];
    if (fd.told != fd.epoch) { fd.told = fd.epoch; fd.a_pts = t; }
    while ((int)(t - fd.a_pts) > 0 && fd.epoch == epoch) { if (!pcm_put(fd.epoch, fd.tag, none, 960, 48000, fd.a_pts, fd.from)) break; fd.a_pts += 20; }
  }
}

static void feeder(void *unused)
{
  static ts t;
  (void)unused;
  ts_init(&t);
  t.video = on_video; t.audio = on_audio; t.ctx = &t;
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
      if (first || piece[i].tag != fd.tag || piece[i].epoch != fd.epoch) { fd.have_base = 0; ts_reset(&t); if (fd.dec && first) aac_reset(fd.dec); fd.from = first ? start_ms : 0; if (first) fd.w = 0; }
      fd.epoch = piece[i].epoch; fd.at = piece[i].at; fd.tag = piece[i].tag;
    }
    pl_give(mx);
    if (p) { ts_push(&t, p, n); pl_free(p); }
    else if (last == 2) pcm_end(fd.epoch);
    else pl_sleep(15);
  }
}

/* ---- the reporter: the server learns where we are; and what has to happen by itself ---- */
static void tell(hc *c, const title *t, const char *how, u32 ms, const char *session)
{
  char p[330], head[80];
  st_fmt(p, sizeof p, "/:/timeline?ratingKey=%s&key=%%2Flibrary%%2Fmetadata%%2F%s&state=%s&time=%u&duration=%u&hasMDE=1", t->id, t->id, how, ms, t->dur);
  st_fmt(head, sizeof head, "X-Plex-Session-Identifier: %s\r\n", session);
  pm_ask(c, "GET", p, head, 0, 262144);
}
static volatile int leaving, left;
static void reporter(void *unused)
{
  static hc c;
  static title was, now;
  static char session[40];
  char said[12] = "";
  u32 at = 0, was_ms = 0, told_dry = 0;
  int open = 0;
  (void)unused;
  hc_init(&c, 10000, 0, 0);
  c.connect_ms = 8000;
  for (;;) {
    pcm_now w;
    const char *how = "stopped";
    int on = 0;
    pcm_where(&w);
    pl_take(mx);
    if (w.epoch == epoch && w.tag >= 0 && w.tag < q_n && w.begun && w.tag != q_i) {      /* the next song is heard now */
      q_i = w.tag; dur_now = q[q_i].dur; start_ms = 0;
    }
    if (state == PLAYING && q_i < q_n && !leaving) {
      now = q[q_i]; on = 1;
      how = paused ? "paused" : w.dry || !w.begun ? "buffering" : "playing";
    }
    pl_give(mx);
    if (on && w.epoch == epoch && w.over && w.begun) {                       /* the end of the title, or of the last song */
      int next, video;
      tell(&c, &now, "stopped", now.dur ? now.dur : w.ms, session); open = 0; said[0] = 0;
      pl_take(mx);
      if (w.epoch == epoch) {
        video = now.kind == 1;
        next = video && !g_set.next && repeat != 2 ? -1 : next_of(q_i);
        if (next >= 0) { q_i = next; begin(0, 1); }
        else { epoch++; state = IDLE; pcm_flush(epoch); }
      }
      pl_give(mx);
      continue;
    }
    if (on && w.dry && w.begun && told_dry != w.epoch + dry_n && w.epoch == epoch) {      /* it has run out: at the second time within three minutes the automatic quality goes down */
      pl_take(mx);
      dry_n = pl_ticks() - dry_at < 180000 ? dry_n + 1 : 1; dry_at = pl_ticks();
      pl_log("player: nothing more to play at the moment, time %u", dry_n);
      if (dry_n >= 2 && !g_set.quality && level > 1 && w.epoch == epoch) { level--; dry_n = 0; pl_log("player: down to quality %d", level); begin(w.ms, 1); }
      told_dry = epoch + dry_n;
      pl_give(mx);
    }
    if (!w.dry && w.begun && told_dry == w.epoch + dry_n) told_dry = 0;
    if (too_slow && on && now.kind == 1 && w.begun && w.epoch == epoch) {      /* the decoder does not keep up */
      too_slow = 0;
      pl_take(mx);
      if (!g_set.quality && level > 1 && w.epoch == epoch) { level = 1; small = 1; pl_log("player: smaller pictures, the decoder cannot do more"); begin(w.ms, 1); }
      pl_give(mx);
    }
    if (open && (!on || !st_eq(was.id, now.id))) { tell(&c, &was, "stopped", was_ms, session); open = 0; said[0] = 0; }
    if (on && w.begun && w.epoch == epoch) was_ms = w.ms;
    else if (on && !open) was_ms = start_ms;
    if (on && (!st_eq(how, said) || pl_ticks() - at >= 10000)) {
      if (!open) new_session(session);
      st_copy(said, sizeof said, how); at = pl_ticks(); was = now; open = 1;
      tell(&c, &now, how, was_ms, session);
    }
    if (!on && c.sock >= 0) hc_close(&c);
    if (leaving && !open) left = 1;
    pl_sleep(200);
  }
}
void player_leave(u32 ms) { u32 t = pl_ticks(); leaving = 1; while (!left && pl_ticks() - t < ms) pl_sleep(20); }

void player_start(void)
{
  mx = pl_mutex_new();
  q = pl_alloc(QUEUE * sizeof *q);
  pcm_start();
  pl_thread_at(loader, 0, 250);
  pl_thread_at(feeder, 0, 247);
  pl_thread(reporter, 0);
}

/* ---- the queue, filled on the thread that was asked (api.c) ---- */
static hc *side(void) { static hc c; static int made; if (!made) { made = 1; hc_init(&c, 12000, 0, 0); } return &c; }

static int fill(js_node *m, title *t)                  /* 1: it can be played */
{
  const char *k = js_str(m, "type", ""), *img = js_str(m, "thumb", "");
  memset(t, 0, sizeof *t);
  t->kind = st_eq(k, "movie") || st_eq(k, "episode") ? 1 : st_eq(k, "track") ? 2 : 0;
  if (!t->kind) return 0;
  st_copy(t->id, sizeof t->id, js_str(m, "ratingKey", "")); st_copy(t->n, sizeof t->n, js_str(m, "title", ""));
  st_copy(t->p, sizeof t->p, js_str(m, "parentTitle", ""));
  st_copy(t->g, sizeof t->g, t->kind == 2 ? js_str(m, "originalTitle", js_str(m, "grandparentTitle", "")) : js_str(m, "grandparentTitle", ""));
  if (t->kind == 2) img = js_str(m, "thumb", js_str(m, "parentThumb", js_str(m, "grandparentThumb", "")));
  else if (st_eq(k, "episode")) img = js_str(m, "grandparentThumb", img);
  st_copy(t->img, sizeof t->img, img); st_copy(t->art, sizeof t->art, js_str(m, "art", ""));
  t->dur = js_num(m, "duration", 0); t->at = js_num(m, "viewOffset", 0); t->i = (short)js_num(m, "index", 0); t->pi = (short)js_num(m, "parentIndex", 0);
  return t->id[0] != 0;
}

/* titles of a list into `to`; those that contain others are not followed. How many, or -1 */
static int titles(const char *path, title *to, int most, const char **e)
{
  st_buf p, b;
  js_arena a;
  js_node *j, *m;
  u32 s;
  int n = 0;
  sb_init(&p); sb_init(&b);
  sb_str(&p, path); sb_str(&p, st_find(path, "?") ? "&" : "?");
  sb_fmt(&p, "excludeElements=Media,Genre,Role,Image,Director,Country,Writer,Guid,UltraBlurColors,Mood&excludeFields=summary,tagline&X-Plex-Container-Start=0&X-Plex-Container-Size=%d", most);
  s = p.failed ? 0 : pm_ask(side(), "GET", p.p, 0, &b, 6u << 20);
  sb_free(&p);
  if (s != 200) { *e = pm_why(side(), s); sb_free(&b); return -1; }
  j = js_parse(b.p, b.len, &a);
  m = js_get(js_get(j, "MediaContainer"), "Metadata");
  for (m = m ? m->child : 0; m && n < most; m = m->next) n += fill(m, &to[n]);
  if (j) js_free(&a);
  sb_free(&b);
  return n;
}

static u32 dice(u32 n) { u32 r; pl_random((u8 *)&r, 4); return r % n; }

const char *player_play(const char *id, const char *list, int ms, int shuffle)
{
  const char *e = 0;
  char path[60];
  title *t = pl_alloc(QUEUE * sizeof *t);
  int n = 0, i, at = 0;
  if (!t) return "Not enough memory.";
  if (*list) n = titles(list, t, QUEUE, &e);
  if (n < 0) { pl_free(t); return e; }
  if (*id) {
    for (at = 0; at < n && !st_eq(t[at].id, id); at++) {}
    if (at == n) {                                     /* not in that list (or no list was given): alone */
      st_fmt(path, sizeof path, "/library/metadata/%s", id);
      n = titles(path, t, 1, &e); at = 0;
      if (n < 0) { pl_free(t); return e; }
      if (!n) {                                        /* a show, season, artist or album: all that is in it */
        st_fmt(path, sizeof path, "/library/metadata/%s/allLeaves", id);
        n = titles(path, t, QUEUE, &e);
        if (n < 0) { pl_free(t); return e; }
        for (at = 0; at < n && t[at].kind == 1 && !t[at].at; at++) {}
        if (at == n) at = 0;
      }
    }
  }
  if (!n) { pl_free(t); return "There is nothing in it that can be played here."; }
  if (shuffle) {
    title x;
    if (!*id) at = (int)dice((u32)n);
    x = t[0]; t[0] = t[at]; t[at] = x; at = 0;
    for (i = n - 1; i > 1; i--) { int k = 1 + (int)dice((u32)i); x = t[i]; t[i] = t[k]; t[k] = x; }
  }
  if (t[at].kind == 1 && pictures == PIC_NONE) { pl_free(t); return "Films and series do not play on this unit: it has no decoder that this app can use. Music does."; }
  pl_take(mx);
  { title *old = q; q = t; t = old; }
  q_n = n; q_i = at; paused = 0; shuffled = shuffle; lost_ours = 0;
  if (repeat == 2) repeat = 0;
  level = g_set.quality ? g_set.quality : small ? 1 : 2; dry_n = 0;
  begin(ms >= 0 ? (u32)ms : q[at].kind == 1 ? q[at].at : 0, 1);
  pl_give(mx);
  pl_free(t);
  pl_log("player: starts, %d in the queue", n);
  return 0;
}

static u32 heard(void) { pcm_now w; pcm_where(&w); return w.epoch == epoch && w.begun ? w.ms : start_ms; }

static void go(int i, u32 ms)                          /* under the lock */
{
  if (q[i].kind == 1 && pictures == PIC_NONE) return;
  q_i = i; begin(ms, 1);
}

const char *player_act(const char *what)
{
  if (st_eq(what, "dare")) { dared = 1; return 0; }
  pl_take(mx);
  if (state == IDLE) { pl_give(mx); return 0; }
  if (st_eq(what, "toggle")) what = paused ? "resume" : "pause";
  if (st_eq(what, "pause")) { paused = 1; lost_ours = 0; pcm_run(0); }
  else if (st_eq(what, "resume")) { paused = 0; lost_ours = 0; if (state == FAILED) begin(start_ms, 1); pcm_run(1); }
  else if (st_eq(what, "again")) { paused = 0; begin(heard(), 1); }
  else if (st_eq(what, "stop")) { epoch++; state = IDLE; paused = 0; pcm_flush(epoch); }
  else if (st_eq(what, "next")) { int k = repeat == 2 ? (q_i + 1 < q_n ? q_i + 1 : -1) : next_of(q_i); if (k >= 0) { paused = 0; go(k, 0); } }
  else if (st_eq(what, "prev")) { u32 at = heard(); paused = 0; if (at > 5000 || !q_i) begin(0, 0); else go(q_i - 1, 0); }
  pl_give(mx);
  return 0;
}

const char *player_jump(int n) { pl_take(mx); if (n >= 0 && n < q_n && state != IDLE) { paused = 0; go(n, 0); } pl_give(mx); return 0; }

const char *player_seek(u32 ms)
{
  pcm_now w;
  pl_take(mx);
  pcm_where(&w);
  if (state != IDLE) {
    if (dur_now && ms + 2000 > dur_now) ms = dur_now > 2000 ? dur_now - 2000 : 0;
    /* the loader may be at the next song already: then what is open there is not this one */
    begin(ms, q[q_i].kind == 2);
  }
  pl_give(mx);
  return 0;
}

const char *player_stream(int audio, int subtitle)
{
  char p[200];
  u32 s, ms;
  int i;
  if (!part_id) return "One moment, please.";
  st_fmt(p, sizeof p, "/library/parts/%u?allParts=1", part_id);
  if (audio >= 0) st_fmt(p + st_len(p), 40, "&audioStreamID=%d", audio);
  if (subtitle >= 0) st_fmt(p + st_len(p), 40, "&subtitleStreamID=%d", subtitle);
  s = pm_ask(side(), "PUT", p, 0, 0, 65536);
  if (s != 200) return pm_why(side(), s);
  pl_take(mx);
  for (i = 0; i < st_n; i++) { if (st[i].kind == 2 && audio >= 0) st[i].on = st[i].id == (u32)audio; if (st[i].kind == 3 && subtitle >= 0) st[i].on = st[i].id == (u32)subtitle; }
  ms = heard();
  if (state == PLAYING) begin(ms, 1);                  /* the server mixes and draws anew from here */
  pl_give(mx);
  return 0;
}
const char *player_repeat(int how) { repeat = how < 0 || how > 2 ? 0 : how; return 0; }

/* ---- the unit's side ---- */
void player_pictures(int s) { if (pictures != s) pl_log("player: pictures: %s", s == PIC_OK ? "can be shown" : s == PIC_NONE ? "not on this unit" : s == PIC_BAD ? "the decoder has failed" : "the decoder is left alone after a bad end"); pictures = s; }
void player_parked(int p) { parked_ = p; }
void player_sound(int o)
{
  if (!mx || o == ours) return;
  if (o < 0) o = 0;
  ours = o;
  pl_take(mx);
  if (!o && state != IDLE && !paused) { paused = 1; lost_ours = 1; pcm_run(0); pl_log("player: another source has the sound: paused"); }
  else if (o && lost_ours) { lost_ours = 0; paused = 0; pcm_run(1); pl_log("player: the sound is back: goes on"); }
  pl_give(mx);
}
int player_wants_sound(void) { return (state == PLAYING || state == OPENING) && !paused; }
void player_slow(void) { too_slow = 1; }
int player_dared(void) { int d = dared; dared = 0; return d; }
int player_picture_on(void) { return state == PLAYING && player_is_parked() && pictures == PIC_OK && q_i < q_n && q[q_i].kind == 1 && pic_w > 0; }
int player_is_parked(void) { return !g_set.stands || parked_ != 0; }
int player_is_film(void) { return state == PLAYING && q_i < q_n && q[q_i].kind == 1; }
void player_showing(player_now *n)
{
  memset(n, 0, sizeof *n);
  if (!mx) return;
  pl_take(mx);
  if (state != IDLE && q_i < q_n) {
    const title *t = &q[q_i];
    n->kind = t->kind;
    st_copy(n->title, sizeof n->title, t->n); st_copy(n->artist, sizeof n->artist, t->g);
    st_copy(n->album, sizeof n->album, t->p); st_copy(n->cover, sizeof n->cover, t->img);
  }
  pl_give(mx);
}

/* ---- for the screens ---- */
static void one(st_buf *b, const title *t)
{
  sb_str(b, "{\"k\":"); sb_json(b, t->id); sb_str(b, ",\"n\":"); sb_json(b, t->n); sb_str(b, ",\"p\":"); sb_json(b, t->p); sb_str(b, ",\"g\":"); sb_json(b, t->g);
  sb_str(b, ",\"img\":"); sb_json(b, t->img); sb_fmt(b, ",\"d\":%u,\"i\":%d,\"pi\":%d,\"video\":%s}", t->dur, t->i, t->pi, t->kind == 1 ? "true" : "false");
}

void player_json(st_buf *b)
{
  pcm_now w;
  u32 ms;
  int i, n = 0;
  if (!mx) { sb_str(b, "null"); return; }
  pl_take(mx);
  if (state == IDLE || q_i >= q_n) { pl_give(mx); sb_str(b, "null"); return; }
  pcm_where(&w);
  ms = heard();
  if (dur_now && ms > dur_now) ms = dur_now;
  sb_fmt(b, "{\"state\":\"%s\",\"why\":", state == FAILED ? "failed" : paused ? "paused" : state == OPENING || w.epoch != epoch || !w.begun || w.dry ? "loading" : "playing"); sb_json(b, why); sb_str(b, ",\"note\":"); sb_json(b, note);
  sb_fmt(b, ",\"ms\":%u,\"dur\":%u,\"at\":%d,\"count\":%d,\"repeat\":%d,\"shuffle\":%d,\"level\":%d,\"pictures\":%d,\"car\":\"%s\",\"view\":%s,\"w\":%d,\"h\":%d,\"lost\":%s,\"now\":", ms, dur_now, q_i, q_n, repeat, shuffled, level, pictures, parked_ < 0 ? "unknown" : parked_ ? "parked" : "driving", player_is_parked() ? "true" : "false", pic_w, pic_h, lost_ours ? "true" : "false");
  one(b, &q[q_i]);
  sb_str(b, ",\"streams\":[");
  for (i = 0; i < st_n; i++) { sb_fmt(b, "%s{\"kind\":%u,\"id\":%u,\"on\":%d,\"name\":", n++ ? "," : "", st[i].kind, st[i].id, st[i].on); sb_json(b, st[i].name); sb_str(b, "}"); }
  sb_str(b, "],\"skip\":");
  for (i = 0; i < span_n && !(ms >= spans[i].from && ms + 3000 < spans[i].to); i++) {}
  if (i < span_n) sb_fmt(b, "{\"what\":\"%s\",\"to\":%u}", spans[i].what == 1 ? "intro" : "credits", spans[i].to); else sb_str(b, "null");
  sb_str(b, "}");
  pl_give(mx);
}

void player_queue_json(st_buf *b)
{
  int i, from;
  pl_take(mx);
  from = q_i > 20 ? q_i - 20 : 0;
  sb_fmt(b, "{\"ok\":true,\"at\":%d,\"from\":%d,\"count\":%d,\"items\":[", q_i, from, q_n);
  for (i = from; i < q_n && i < from + 120; i++) { if (i > from) sb_str(b, ","); one(b, &q[i]); }
  sb_str(b, "]}");
  pl_give(mx);
}
