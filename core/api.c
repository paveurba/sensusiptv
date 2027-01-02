/* api.c - the core's address for the screens: HTTP on 127.0.0.1, one request for each connection.
 *   GET  /api/state /api/groups /api/list /api/log
 *   POST /api/<what>       see post() below; each stands for one function of app.h. None of them waits for the network */
#include "app.h"
#include "platform/platform.h"

/* the value of one parameter, decoded; 0 if it is not there */
static int query(const char *q, const char *key, char *out, u32 cap)
{
  u32 klen = st_len(key);
  out[0] = 0;
  while (q && *q) {
    if (st_starts(q, key) && q[klen] == '=') {
      u32 n = 0;
      for (q += klen + 1; *q && *q != '&' && n + 1 < cap; q++) {
        if (*q == '%' && st_hexval(q[1]) >= 0 && st_hexval(q[2]) >= 0) { out[n++] = (char)(st_hexval(q[1]) * 16 + st_hexval(q[2])); q += 2; }
        else out[n++] = *q == '+' ? ' ' : *q;
      }
      if (*q && *q != '&') {                           /* cut: not in the middle of a letter */
        while (n && ((u8)out[n - 1] & 0xC0) == 0x80) n--;
        if (n && ((u8)out[n - 1] & 0x80)) n--;
      }
      out[n] = 0;
      return 1;
    }
    while (*q && *q != '&') q++;
    if (*q) q++;
  }
  return 0;
}

static int number(const char *q, const char *key, int dflt)
{
  char t[20];
  u32 v;
  if (!query(q, key, t, sizeof t)) return dflt;
  if (!st_parse_u32(t[0] == '-' ? t + 1 : t, &v) || v > 0x7fffffffu) return dflt;
  return t[0] == '-' ? -(int)v : (int)v;
}

static void result(st_buf *b, const char *error)
{
  if (!error) { sb_str(b, "{\"ok\":true}"); return; }
  sb_free(b); sb_init(b);
  sb_str(b, "{\"ok\":false,\"error\":"); sb_json(b, error); sb_str(b, "}");
}

static void answer(int s, st_buf *b, int status, const char *type)
{
  char head[240];
  int n;
  if (b->failed) { sb_free(b); sb_init(b); status = 500; type = 0; result(b, "Not enough memory."); }
  n = st_fmt(head, sizeof head, "HTTP/1.1 %d %s\r\nContent-Type: %s\r\nContent-Length: %u\r\nCache-Control: %s\r\nConnection: close\r\n\r\n", status, status == 200 ? "OK" : "Error",
             type ? type : "application/json; charset=utf-8", b->len, type ? "max-age=86400" : "no-store");
  if (pl_send(s, head, (u32)n) == 0 && b->len) pl_send(s, b->p, b->len);
  sb_free(b);
  pl_closesock(s);
}

static void state(st_buf *b)
{
  sb_str(b, "{\"version\":\"" ST_VERSION "\",");
  tv_json(b);
  sb_fmt(b, ",\"set\":{\"quality\":%d,\"display\":%d,\"decoder\":%d,\"stands\":%d,\"zoom\":%d},\"play\":", g_set.quality, g_set.display, g_set.decoder, g_set.stands, g_set.zoom);
  player_json(b);
  sb_str(b, "}");
}

static void log_json(st_buf *b)
{
  char p[340], *text;
  u32 n = 0, from;
  st_fmt(p, sizeof p, "%s\\app.log", g_data);
  text = pl_read_all(p, &n, 1u << 20);
  from = n > 6000 ? n - 6000 : 0;
  while (text && from && from < n && text[from - 1] != '\n') from++;
  sb_str(b, "{\"ok\":true,\"text\":"); sb_json(b, text ? text + from : ""); sb_str(b, "}");
  pl_free(text);
}

/* ---- what is done at once ---- */
static int get(const char *path, const char *q, st_buf *b)
{
  char g[200], w[200];
  const char *e = 0;
  if (st_eq(path, "/api/state")) state(b);
  else if (st_eq(path, "/api/log")) log_json(b);
  else if (st_eq(path, "/api/groups")) e = tv_groups(b);
  else if (st_eq(path, "/api/list")) { query(q, "g", g, sizeof g); query(q, "q", w, sizeof w); e = tv_list(g, w, (u32)number(q, "start", 0), (u32)number(q, "size", 60), b); }
  else return 0;
  if (e) result(b, e);
  return 1;
}

static const char *post(const char *path, const char *q, int *known)
{
  static char a[URL_MOST];                             /* one thread serves them all */
  char b[200], c[200];
  *known = 1;
#define IS(p) st_eq(path, "/api/" p)
  if (IS("play")) { query(q, "g", b, sizeof b); query(q, "q", c, sizeof c); return player_play((u32)number(q, "k", 0), (u32)number(q, "s", 0), b, c); }
  if (IS("act")) { query(q, "what", b, sizeof b); return player_act(b); }
  if (IS("sound")) return player_stream(number(q, "n", -1));
  if (IS("favourite")) return tv_favourite((u32)number(q, "k", 0), (u32)number(q, "s", 0), number(q, "on", 1));
  if (IS("source")) { query(q, "url", a, sizeof a); return tv_source(a); }
  if (IS("usb")) return tv_usb();
  if (IS("report")) return tv_report();
  if (IS("refresh")) return tv_refresh();
  if (IS("passenger")) return player_passenger((u32)number(q, "drive", 0));
  if (IS("set")) { query(q, "key", b, sizeof b); query(q, "value", c, sizeof c); return settings_put(b, c); }
#ifndef ST_IHU
  if (IS("test")) { int v = number(q, "parked", -1); if (v >= 0) player_parked(v); v = number(q, "ours", -1); if (v >= 0) player_sound(v); v = number(q, "pictures", -1); if (v >= 0) player_pictures(v); if (number(q, "long", 0)) player_stood_long(); return 0; }
#endif
#undef IS
  *known = 0;
  return "Unknown address.";
}

static void handle(int s, char *req)
{
  char *path, *q, *end;
  st_buf out;
  int is_post, status = 200, known = 1;
  is_post = st_starts(req, "POST ");
  if (!is_post && !st_starts(req, "GET ")) { pl_closesock(s); return; }
  path = req + (is_post ? 5 : 4);
  for (end = path; *end && *end != ' ' && *end != '\r' && *end != '\n'; end++) {}
  *end = 0;
  for (q = path; *q && *q != '?'; q++) {}
  if (*q) *q++ = 0;
  sb_init(&out);
  if (is_post) { const char *e = post(path, q, &known); result(&out, e); if (!known) status = 404; }
  else if (!get(path, q, &out)) { status = 404; result(&out, "There is nothing at that address."); }
  answer(s, &out, status, 0);
}

#define CONNS 24
typedef struct { int s; u32 n, at; char req[4096]; } conn;
static conn *conns[CONNS];                             /* the first open_ of them are open */
static int open_;

int api_serve(u16 port)
{
  int ls = pl_listen_loopback(port), i;
  if (ls < 0) { pl_log("cannot listen on 127.0.0.1:%u", (u32)port); return -1; }
  for (i = 0; i < CONNS; i++) if (!(conns[i] = pl_alloc(sizeof(conn)))) return -1;
  pl_log("listening on 127.0.0.1:%u", (u32)port);
  /* Qt opens more connections than it uses, and keeps the others for later. So all of them are watched at the same time: waiting for one that
     says nothing would hold up the buttons */
  for (;;) {
    int socks[CONNS + 1], k;
    u32 ready;
    socks[0] = ls;
    for (k = 0; k < open_; k++) socks[k + 1] = conns[k]->s;
    ready = pl_ready(socks, open_ + 1, 1000);
    if (!ready) { static u32 last; if (pl_ticks() - last < 5) pl_sleep(100); last = pl_ticks(); }      /* select itself fails: no wild loop */
    for (k = open_ - 1; k >= 0; k--) {
      conn *c = conns[k];
      int done = 0;
      if (ready >> (k + 1) & 1) {
        int r = pl_recv(c->s, c->req + c->n, (u32)(sizeof c->req - 1 - c->n), 0);
        if (r <= 0) { pl_closesock(c->s); done = 1; }
        else {
          c->n += (u32)r; c->req[c->n] = 0; c->at = pl_ticks();
          if (st_find(c->req, "\r\n\r\n")) { handle(c->s, c->req); done = 1; }      /* nothing here has a body */
          else if (c->n >= sizeof c->req - 1) { pl_closesock(c->s); done = 1; }
        }
      } else if (pl_ticks() - c->at > 60000) { pl_closesock(c->s); done = 1; }
      if (done) { open_--; conns[k] = conns[open_]; conns[open_] = c; }
    }
    if (ready & 1) {
      int s = pl_accept(ls, 0);
      if (s >= 0) {
        conn *c;
        if (open_ == CONNS) {                          /* the one that has said nothing for the longest gives way */
          int old = 0;
          for (k = 1; k < open_; k++) if (pl_ticks() - conns[k]->at > pl_ticks() - conns[old]->at) old = k;
          c = conns[old]; pl_closesock(c->s); open_--; conns[old] = conns[open_]; conns[open_] = c;
        }
        c = conns[open_++]; c->s = s; c->n = 0; c->at = pl_ticks();
      }
    }
  }
}
void api_thread(void *port) { api_serve((u16)(size_t)port); }
