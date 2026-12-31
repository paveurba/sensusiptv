/* plex.c - the account: logging in with a code that is confirmed on the phone, the people of a Plex Home, the servers, and the way to the
 * one in use. All of it happens on one thread; the rest of the core asks for the server with pm_to.
 *
 * Plex's own login for apps (developer.plex.tv): a code from plex.tv, which the user confirms at plex.tv/link; until then plex.tv is asked
 * now and then whether it has happened, and then gives a token. No password is ever typed here. The token is kept in the data folder of
 * this app and never written to the log, nor is a name, a title, a server's name or address. */
#include "app.h"
#include "platform/platform.h"
#include "qr.h"

#define SERVERS 12
#define WAYS 10
#define USERS 16
#define LIBS 40
typedef struct { char uri[200]; u8 local, relay; } way;
typedef struct { char id[64], name[80], token[80]; u8 owned, here; way w[WAYS]; u32 n; } server;
typedef struct { char uuid[48], name[64]; u8 locked, admin; } person;
typedef struct { char id[12], type[12], name[80]; } library;

char g_ident[400];
static char tv[80] = "https://plex.tv";
static pl_mutex mx;                                    /* over all that follows */
static char master[80], user_token[80];                /* the account's token; that of the person of the Home who is chosen, "" the account itself */
static char user_name[80], user_id[48], client[40];
static server sv[SERVERS]; static u32 sv_n;
static person who[USERS]; static u32 who_n;
static library lib[LIBS]; static u32 lib_n;
static char now_id[64], now_name[80], now_base[200], now_token[80];    /* the server in use; base "" : no connection */
static int now_way;                                    /* 0 over the internet, 1 in the same network, 2 by Plex's relay */
static volatile u32 serial = 1;
static enum { STARTING, SIGNED_OUT, CONNECTING, READY, OFFLINE } phase;
static char trouble[200];
static struct { int on, size; char state[8], code[12], why[160], qr[1700]; } sign;      /* state: ask, wait, check, failed */
static volatile int sign_want;                         /* grows with each code that is asked for; 0: none is wanted */
static char pin_error[120];

/* ---- jobs ---- */
enum { J_CONNECT = 1, J_REFRESH, J_SERVER, J_USER, J_SIGNOUT };
typedef struct { int what; char a[64], b[16]; } job;
static job jobs[8]; static u32 job_in, job_out;
static const char *give(int what, const char *a, const char *b)
{
  u32 i;
  const char *r = 0;
  pl_take(mx);
  for (i = job_out; i != job_in; i++) if (jobs[i % 8].what == what && what <= J_REFRESH) { pl_give(mx); return 0; }
  if (job_in - job_out >= 8) r = "One moment, please.";
  else { job *j = &jobs[job_in % 8]; j->what = what; st_copy(j->a, sizeof j->a, a); st_copy(j->b, sizeof j->b, b); job_in++; }
  pl_give(mx);
  return r;
}

void sb_url(st_buf *b, const char *s)
{
  static const char H[] = "0123456789ABCDEF";
  for (; *s; s++) {
    u8 c = (u8)*s;
    if ((c >= '0' && c <= '9') || (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || c == '-' || c == '_' || c == '.' || c == '~') sb_add(b, s, 1);
    else { char e[3] = { '%', H[c >> 4], H[c & 15] }; sb_add(b, e, 3); }
  }
}

static void set_phase(int p, const char *why) { pl_take(mx); phase = p; st_copy(trouble, sizeof trouble, why ? why : ""); pl_give(mx); }

/* ---- what is kept ---- */
static void save(void)
{
  st_buf b;
  sb_init(&b);
  pl_take(mx);
  sb_str(&b, "client "); sb_str(&b, client);
  if (master[0]) {
    sb_str(&b, "\ntoken "); sb_str(&b, master);
    if (user_token[0]) { sb_str(&b, "\nusertoken "); sb_str(&b, user_token); }
    sb_str(&b, "\nuser "); sb_str(&b, user_name); sb_str(&b, "\nuserid "); sb_str(&b, user_id);
    if (now_id[0]) { sb_str(&b, "\nserver "); sb_str(&b, now_id); sb_str(&b, "\nservername "); sb_str(&b, now_name); }
    if (now_base[0]) { sb_str(&b, "\nbase "); sb_str(&b, now_base); sb_str(&b, "\nservertoken "); sb_str(&b, now_token); sb_fmt(&b, "\nway %d", now_way); }
  }
  sb_str(&b, "\n");
  pl_give(mx);
  store_write("account.txt", &b);
  if (b.p) memset(b.p, 0, b.len);
  sb_free(&b);
}

static void load(void)
{
  char *t = store_read("account.txt"), v[12];
  store_get(t, "client", client, sizeof client);
  if (st_len(client) != 36) {                          /* a name for this app on this unit, by which Plex tells apart the devices of an account */
    u8 r[16];
    char h[33];
    pl_random(r, 16);
    r[6] = (u8)((r[6] & 15) | 0x40); r[8] = (u8)((r[8] & 63) | 0x80);
    st_hex(h, r, 16);
    u32 i, o = 0;
    for (i = 0; i < 32; i++) { if (i == 8 || i == 12 || i == 16 || i == 20) client[o++] = '-'; client[o++] = h[i]; }
    client[o] = 0;
    save();
  }
  store_get(t, "token", master, sizeof master);
  if (master[0]) {
    store_get(t, "usertoken", user_token, sizeof user_token); store_get(t, "user", user_name, sizeof user_name); store_get(t, "userid", user_id, sizeof user_id);
    store_get(t, "server", now_id, sizeof now_id); store_get(t, "servername", now_name, sizeof now_name);
    store_get(t, "base", now_base, sizeof now_base); store_get(t, "servertoken", now_token, sizeof now_token);
    if (store_get(t, "way", v, sizeof v)) now_way = v[0] - '0';
  }
  if (t) memset(t, 0, st_len(t));
  pl_free(t);
  /* a platform the server does not know makes it refuse to play (400), measured with Plex Media Server 1.43: hence Generic */
  st_fmt(g_ident, sizeof g_ident, "X-Plex-Client-Identifier: %s\r\nX-Plex-Product: Player for Plex\r\nX-Plex-Version: " ST_VERSION "\r\nX-Plex-Platform: Generic\r\nX-Plex-Platform-Version: 3\r\nX-Plex-Device: Sensus\r\nX-Plex-Device-Name: Car\r\n", client);
}

/* ---- plex.tv ---- */
/* the status, 0 with c->err; b gets the answer */
static u32 tv_ask(hc *c, const char *method, const char *path, const char *token, st_buf *b)
{
  char head[600];
  u32 status;
  sb_init(b);
  if (hc_to(c, tv)) return 0;
  st_copy(head, sizeof head, g_ident);
  if (token && *token) { st_cat(head, sizeof head, "X-Plex-Token: "); st_cat(head, sizeof head, token); st_cat(head, sizeof head, "\r\n"); }
  status = hc_request(c, method, path, head) ? 0 : c->status;
  memset(head, 0, sizeof head);
  if (status && hc_body(c, b, 2u << 20)) status = 0;
  if (!status) { sb_free(b); pl_log("plex.tv: %s", c->err); }
  else if (status >= 300) pl_log("plex.tv: status %u", status);
  return status;
}
static const char *token_now(void) { return user_token[0] ? user_token : master; }

static void read_user(js_node *j)                      /* v2/user */
{
  const char *n = js_str(j, "title", "");
  if (!*n) n = js_str(j, "friendlyName", "");
  if (!*n) n = js_str(j, "username", "");
  pl_take(mx);
  if (*n) st_copy(user_name, sizeof user_name, n);
  st_copy(user_id, sizeof user_id, js_str(j, "uuid", user_id));
  pl_give(mx);
}

static void read_people(js_node *j)
{
  js_node *l = j && j->type == JS_ARR ? j : js_get(j, "users");
  pl_take(mx);
  who_n = 0;
  for (l = l ? l->child : 0; l && who_n < USERS; l = l->next) {
    person *p = &who[who_n];
    const char *n = js_str(l, "title", "");
    st_copy(p->uuid, sizeof p->uuid, js_str(l, "uuid", ""));
    st_copy(p->name, sizeof p->name, *n ? n : js_str(l, "username", ""));
    p->locked = (u8)js_bool(l, "protected", 0); p->admin = (u8)js_bool(l, "admin", 0);
    if (p->uuid[0]) who_n++;
  }
  pl_give(mx);
}

static int read_servers(js_node *j)
{
  js_node *l = j && j->type == JS_ARR ? j->child : 0, *w;
  pl_take(mx);
  sv_n = 0;
  for (; l && sv_n < SERVERS; l = l->next) {
    server *s = &sv[sv_n];
    if (!st_find(js_str(l, "provides", ""), "server")) continue;
    memset(s, 0, sizeof *s);
    st_copy(s->id, sizeof s->id, js_str(l, "clientIdentifier", "")); st_copy(s->name, sizeof s->name, js_str(l, "name", "Plex Media Server"));
    st_copy(s->token, sizeof s->token, js_str(l, "accessToken", ""));
    s->owned = (u8)js_bool(l, "owned", 0); s->here = (u8)js_bool(l, "publicAddressMatches", 0);
    for (w = js_get(l, "connections"), w = w ? w->child : 0; w && s->n < WAYS; w = w->next) {
      way *y = &s->w[s->n];
      if (js_bool(w, "IPv6", 0)) continue;
      st_copy(y->uri, sizeof y->uri, js_str(w, "uri", ""));
      y->local = (u8)js_bool(w, "local", 0); y->relay = (u8)js_bool(w, "relay", 0);
      if (y->uri[0]) s->n++;
    }
    if (s->id[0]) sv_n++;
  }
  l = 0;
  pl_give(mx);
  pl_log("%u server(s) in the account", sv_n);
  return (int)sv_n;
}

/* asks plex.tv for the user, the people of the Home and the servers. 0 ok, 1: the login is not valid any more, -1 no connection */
static int refresh(hc *c)
{
  st_buf b;
  js_arena a;
  js_node *j;
  u32 s = tv_ask(c, "GET", "/api/v2/user", token_now(), &b);
  if (s == 401) { sb_free(&b); return 1; }
  if (s != 200) { sb_free(&b); return -1; }
  if ((j = js_parse(b.p, b.len, &a)) != 0) { read_user(j); js_free(&a); }
  sb_free(&b);
  s = tv_ask(c, "GET", "/api/v2/home/users", master, &b);
  if (s == 200 && (j = js_parse(b.p, b.len, &a)) != 0) { read_people(j); js_free(&a); }
  sb_free(&b);
  s = tv_ask(c, "GET", "/api/v2/resources?includeHttps=1&includeRelay=1&includeIPv6=0", token_now(), &b);
  if (s == 200 && (j = js_parse(b.p, b.len, &a)) != 0) { read_servers(j); js_free(&a); } else s = 0;
  sb_free(&b);
  return s == 200 ? 0 : -1;
}

/* ---- the server ---- */
static int read_libraries(st_buf *b)
{
  js_arena a;
  js_node *j = js_parse(b->p, b->len, &a), *d;
  if (!j) return -1;
  d = js_get(js_get(j, "MediaContainer"), "Directory");
  pl_take(mx);
  lib_n = 0;
  for (d = d ? d->child : 0; d && lib_n < LIBS; d = d->next) {
    const char *t = js_str(d, "type", "");
    if (!st_eq(t, "movie") && !st_eq(t, "show") && !st_eq(t, "artist")) continue;      /* photos are nothing for a car */
    st_copy(lib[lib_n].id, sizeof lib[0].id, js_str(d, "key", "")); st_copy(lib[lib_n].type, sizeof lib[0].type, t); st_copy(lib[lib_n].name, sizeof lib[0].name, js_str(d, "title", ""));
    lib_n++;
  }
  pl_give(mx);
  js_free(&a);
  return 0;
}

/* 1: the server answers there and lets us in; 0: not; -1: it does not accept the token */
static int try_way(hc *c, const char *uri, const char *token, int patient)
{
  char head[600];
  st_buf b;
  int r = 0;
  sb_init(&b);
  c->connect_ms = patient ? 12000 : 5000;
  if (!hc_to(c, uri)) {
    st_fmt(head, sizeof head, "%sX-Plex-Token: %s\r\n", g_ident, token);
    if (!hc_request(c, "GET", "/library/sections", head) && !hc_body(c, &b, 1u << 20)) r = c->status == 200 ? !read_libraries(&b) : c->status == 401 ? -1 : 0;
    if (!r) pl_log("server: no use, %s, status %u", c->status ? "it answers" : c->err, c->status);
    memset(head, 0, sizeof head);
  } else pl_log("server: %s", c->err);
  sb_free(&b);
  hc_close(c);
  c->connect_ms = 12000;
  return r;
}

static void use(const char *id, const char *name, const char *base, const char *token, int kind)
{
  pl_take(mx);
  if (serial == 1 || !st_eq(now_id, id) || !st_eq(now_token, token)) serial++;      /* found again by another way it is still the same: the screens stay as they are */
  st_copy(now_id, sizeof now_id, id); st_copy(now_name, sizeof now_name, name); st_copy(now_base, sizeof now_base, base); st_copy(now_token, sizeof now_token, token);
  now_way = kind;
  pl_give(mx);
  pl_log("server: connected %s", kind == 2 ? "by Plex's relay" : kind == 1 ? "in the same network" : "over the internet");
  save();
  set_phase(READY, 0);
}

/* The way that worked last is tried first, without asking plex.tv. Then the others: a server in the same network at its address there, one elsewhere
 * over the internet, and Plex's relay (slow, 2 Mbit/s at most) only when nothing else works. */
static int connect_to(hc *c, const server *s)
{
  static const u8 ORDER[2][3] = { { 0, 2, 1 }, { 1, 0, 2 } };     /* kinds of way, by whether the server is here */
  int k, denied = 0;
  u32 i;
  for (k = 0; k < 3; k++) for (i = 0; i < s->n; i++) {
    int kind = s->w[i].relay ? 2 : s->w[i].local ? 1 : 0, r;
    if (kind != ORDER[s->here][k]) continue;
    r = try_way(c, s->w[i].uri, s->token, kind == 2);
    if (r > 0) { use(s->id, s->name, s->w[i].uri, s->token, kind); return 1; }
    if (r < 0) denied = 1;
  }
  return denied ? -1 : 0;
}

static void forget_login(const char *why)
{
  pl_take(mx);
  memset(master, 0, sizeof master); memset(user_token, 0, sizeof user_token); memset(now_token, 0, sizeof now_token);
  user_name[0] = user_id[0] = now_id[0] = now_name[0] = now_base[0] = 0; sv_n = who_n = lib_n = 0; serial++;
  pl_give(mx);
  lib_forget();
  save();
  set_phase(SIGNED_OUT, why);
}

static void connect_any(hc *c, const char *wanted, int ask_first)
{
  static server s;
  char id[64];
  u32 i, pass;
  int r;
  set_phase(CONNECTING, 0);
  if (!ask_first && now_base[0]) {
    static char base[200], token[80];
    st_copy(base, sizeof base, now_base); st_copy(token, sizeof token, now_token);
    if (try_way(c, base, token, 0) > 0) { use(now_id, now_name, base, token, now_way); return; }
  }
  st_copy(id, sizeof id, *wanted ? wanted : now_id);
  r = refresh(c);
  if (r > 0 && user_token[0]) {                        /* the person's token has run out: back to the account's own */
    pl_take(mx); user_token[0] = 0; pl_give(mx);
    r = refresh(c);
  }
  hc_close(c);
  if (r > 0) { forget_login("Your Plex login is not valid any more. Please log in again."); return; }
  if (r < 0 && !sv_n) { set_phase(OFFLINE, "No connection to Plex. Is the car online?"); return; }
  if (!sv_n) { set_phase(OFFLINE, "There is no server in this Plex account."); return; }
  /* the one that was wanted or used last; then your own; then those of friends */
  for (pass = 0; pass < 3; pass++) for (i = 0; i < sv_n; i++) {
    int same = st_eq(sv[i].id, id);
    if (pass == 0 ? !same : same || (pass == 1) != (sv[i].owned != 0)) continue;
    s = sv[i];
    r = connect_to(c, &s);
    if (r > 0) return;
    if (pass == 0 && *wanted) { set_phase(OFFLINE, r < 0 ? "This server does not let you in." : "This server cannot be reached from here. Is remote access switched on there?"); return; }
  }
  set_phase(OFFLINE, "Your server cannot be reached from here. Is it on, and is remote access switched on there?");
}

static void switch_user(hc *c, const char *uuid, const char *pin)
{
  st_buf p, b;
  js_arena a;
  js_node *j;
  u32 s;
  char t[80] = "";
  sb_init(&p);
  sb_str(&p, "/api/v2/home/users/"); sb_url(&p, uuid); sb_str(&p, "/switch");
  if (*pin) { sb_str(&p, "?pin="); sb_url(&p, pin); }
  s = p.failed ? 0 : tv_ask(c, "POST", p.p, master, &b);
  if (p.p) memset(p.p, 0, p.len);
  sb_free(&p);
  if (!s) { pl_take(mx); st_copy(pin_error, sizeof pin_error, "No connection to Plex."); pl_give(mx); return; }
  if ((s == 200 || s == 201) && (j = js_parse(b.p, b.len, &a)) != 0) {
    st_copy(t, sizeof t, js_str(j, "authToken", js_str(j, "authenticationToken", "")));
    js_free(&a);
  }
  if (b.p) memset(b.p, 0, b.len);
  sb_free(&b);
  pl_take(mx);
  st_copy(pin_error, sizeof pin_error, t[0] ? "" : s == 401 || s == 403 ? "That is not the right PIN." : "Plex did not change the user.");
  if (t[0]) { st_copy(user_token, sizeof user_token, t); now_base[0] = 0; lib_n = 0; serial++; }
  pl_give(mx);
  if (!t[0]) return;
  memset(t, 0, sizeof t);
  lib_forget();
  player_act("stop");
  connect_any(c, "", 1);
}

/* ---- logging in ---- */
static void sign_say(const char *state, const char *why) { pl_take(mx); st_copy(sign.state, sizeof sign.state, state); st_copy(sign.why, sizeof sign.why, why); pl_give(mx); }
static void sign_in(hc *c)
{
  int mine = sign_want;
  char path[60], id[24] = "";
  st_buf b;
  js_arena a;
  js_node *j, *n;
  u32 s, asked = 0, from = 0, last = 900;
  sign_say("ask", "");
  while (sign_want == mine) {
    if (!id[0] || pl_ticks() - from > (last > 60 ? last - 30 : 30) * 1000u) {      /* a code, and a new one before it runs out */
      char code[12] = "", url[80];
      s = tv_ask(c, "POST", "/api/v2/pins", 0, &b);
      id[0] = 0;
      if ((s == 200 || s == 201) && (j = js_parse(b.p, b.len, &a)) != 0) {
        n = js_get(j, "id");
        if (n && n->str) st_copy(id, sizeof id, n->str);
        st_copy(code, sizeof code, js_str(j, "code", ""));
        last = js_num(j, "expiresIn", 900); if (last > 1800) last = 1800;
        js_free(&a);
      }
      sb_free(&b);
      if (!id[0] || !code[0]) {
        id[0] = 0;
        sign_say("failed", s ? "Plex did not give a code. Try again a little later." : "No connection to Plex yet. The car may take a few minutes to get online; this goes on trying.");
        for (from = pl_ticks(); sign_want == mine && (s || pl_ticks() - from < 10000); ) pl_sleep(200);      /* the car's connection comes up to five minutes after its start */
        continue;
      }
      from = pl_ticks(); asked = from;
      st_fmt(url, sizeof url, "https://plex.tv/link/?pin=%s", code);
      pl_take(mx);
      sign.size = qr_make(url, sign.qr, sizeof sign.qr); st_copy(sign.code, sizeof sign.code, code);
      pl_give(mx);
      sign_say("wait", "");
      pl_log("login: a code is shown");
    }
    if (pl_ticks() - asked < 2000) { pl_sleep(100); continue; }
    st_fmt(path, sizeof path, "/api/v2/pins/%s", id);
    s = tv_ask(c, "GET", path, 0, &b);
    asked = pl_ticks();
    if (s == 200 && (j = js_parse(b.p, b.len, &a)) != 0) {
      const char *t = js_str(j, "authToken", "");
      if (*t && sign_want == mine) { pl_take(mx); st_copy(master, sizeof master, t); user_token[0] = 0; pl_give(mx); sign_want = 0; }
      js_free(&a);
    } else if (s == 404) id[0] = 0;
    if (s) sign_say("wait", ""); else sign_say("wait", "No connection to Plex at the moment.");
    if (b.p) memset(b.p, 0, b.len);
    sb_free(&b);
    if (master[0]) {
      pl_log("login: done");
      sign_say("check", "");
      save();
      connect_any(c, "", 1);
      sign_say("", "");
      return;
    }
  }
}

/* ---- the thread ---- */
static int sign_over(void *was) { (void)was; return 0; }
static void work(void *unused)
{
  static hc c;
  u32 tried = 0, pause = 15000;
  (void)unused;
  hc_init(&c, 12000, sign_over, 0);
  if (master[0]) connect_any(&c, "", 0); else set_phase(SIGNED_OUT, 0);
  tried = pl_ticks();
  for (;;) {
    job j = { 0, "", "" };
    pl_take(mx);
    if (job_in != job_out) j = jobs[job_out++ % 8];
    pl_give(mx);
    if (j.what == J_CONNECT && master[0]) connect_any(&c, "", 0);
    else if (j.what == J_REFRESH && master[0]) connect_any(&c, "", 1);
    else if (j.what == J_SERVER && master[0]) {
      player_act("stop"); lib_forget();
      connect_any(&c, j.a, 1);
    } else if (j.what == J_USER && master[0]) switch_user(&c, j.a, j.b);
    else if (j.what == J_SIGNOUT && master[0]) {
      st_buf b;
      player_act("stop");
      set_phase(CONNECTING, 0);
      tv_ask(&c, "DELETE", "/api/v2/users/signout", master, &b);      /* the token is of no use to anyone from then on; without a connection it is only forgotten here */
      sb_free(&b);
      forget_login("");
      pl_log("logged out");
    }
    memset(&j, 0, sizeof j);
    if (sign_want && !master[0]) sign_in(&c);
    if (phase == READY) pause = 15000;
    if (phase != OFFLINE) tried = pl_ticks();
    else if (pl_ticks() - tried > pause) { pause = pause < 60000 ? pause * 2 : pause; if (master[0]) connect_any(&c, "", 0); tried = pl_ticks(); }
    if (c.sock >= 0 && phase == READY) hc_close(&c);
    permit_idle();
    pl_sleep(100);
  }
}

void plex_start(const char *plex_tv)
{
  mx = pl_mutex_new();
  if (plex_tv) st_copy(tv, sizeof tv, plex_tv);
  load();
  pl_thread(work, 0);
}

/* ---- for the rest of the core ---- */
int pm_to(hc *c, char *head, u32 cap)
{
  int r = -1;
  pl_take(mx);
  if (now_base[0] && phase != SIGNED_OUT) {
    r = hc_to(c, now_base);
    st_fmt(head, cap, "%sX-Plex-Token: %s\r\n", g_ident, now_token);
  } else st_copy(c->err, sizeof c->err, "there is no connection to a server");
  pl_give(mx);
  return r;
}

void pm_lost(void) { if (phase == READY) { set_phase(OFFLINE, "The connection to your server is lost."); give(J_CONNECT, "", ""); } }

u32 pm_ask(hc *c, const char *method, const char *path, const char *more, st_buf *b, u32 most)
{
  char head[1700];
  st_buf none;
  u32 s;
  sb_init(&none);
  c->status = 0; c->no_way = 0;
  if (pm_to(c, head, sizeof head)) return 0;
  if (more) st_cat(head, sizeof head, more);
  s = hc_request(c, method, path, head) ? 0 : c->status;
  memset(head, 0, sizeof head);
  if (s && hc_body(c, b ? b : &none, most)) s = c->sock < 0 && st_starts(c->err, "the answer is too long") ? 1 : 0;      /* 1: the way there is all right */
  sb_free(&none);
  if (!s && !(c->stopped && c->stopped(c->ctx))) pm_lost();
  if (s == 401) give(J_REFRESH, "", "");
  if (s != 200) pl_log("server: %s, status %u", s ? "it answers" : c->err, s);
  return s;
}
u32 pm_serial(void) { return serial; }
const char *pm_why(const hc *c, u32 s)
{
  (void)c;
  return s == 0 ? "No connection to your server." : s == 401 || s == 403 ? "Your server does not allow this." : s == 404 ? "That is not on your server any more." : s == 503 ? "Your server is just starting." : s == 1 ? "Your server gave an answer that cannot be used." : "Your server could not do this.";
}

/* ---- for the screens ---- */
const char *plex_signin(int on)
{
  static int count;
  if (on && master[0]) return "You are logged in already.";
  if (on) { sign_say("ask", ""); sign_want = ++count; } else sign_want = 0;
  return 0;
}
const char *plex_signout(void) { return give(J_SIGNOUT, "", ""); }
const char *plex_server(const char *id) { return give(J_SERVER, id, ""); }
const char *plex_user(const char *uuid, const char *pin) { pl_take(mx); st_copy(pin_error, sizeof pin_error, "..."); pl_give(mx); return give(J_USER, uuid, pin); }
const char *plex_refresh(void) { return give(J_REFRESH, "", ""); }

void plex_json(st_buf *b)
{
  static const char *const P[] = { "start", "login", "connect", "ready", "offline" };
  u32 i;
  pl_take(mx);
  sb_fmt(b, "\"phase\":\"%s\",\"serial\":%u,\"why\":", P[phase], serial); sb_json(b, trouble);
  sb_str(b, ",\"user\":"); sb_json(b, user_name); sb_str(b, ",\"userId\":"); sb_json(b, user_id); sb_str(b, ",\"pinError\":"); sb_json(b, pin_error);
  sb_str(b, ",\"server\":"); sb_json(b, now_name); sb_str(b, ",\"serverId\":"); sb_json(b, now_id); sb_fmt(b, ",\"way\":%d", now_way);
  sb_str(b, ",\"signin\":");
  if (sign_want || st_eq(sign.state, "check")) { sb_str(b, "{\"state\":"); sb_json(b, sign.state); sb_str(b, ",\"why\":"); sb_json(b, sign.why); sb_str(b, ",\"code\":"); sb_json(b, sign.code); sb_fmt(b, ",\"size\":%d,\"qr\":", sign.size); sb_json(b, sign.qr); sb_str(b, "}"); }
  else sb_str(b, "null");
  sb_str(b, ",\"servers\":[");
  for (i = 0; i < sv_n; i++) { sb_str(b, i ? ",{\"id\":" : "{\"id\":"); sb_json(b, sv[i].id); sb_str(b, ",\"name\":"); sb_json(b, sv[i].name); sb_fmt(b, ",\"owned\":%d}", sv[i].owned); }
  sb_str(b, "],\"users\":[");
  for (i = 0; i < who_n; i++) { sb_str(b, i ? ",{\"id\":" : "{\"id\":"); sb_json(b, who[i].uuid); sb_str(b, ",\"name\":"); sb_json(b, who[i].name); sb_fmt(b, ",\"locked\":%d}", who[i].locked); }
  sb_str(b, "],\"libs\":[");
  for (i = 0; i < lib_n; i++) { sb_str(b, i ? ",{\"id\":" : "{\"id\":"); sb_json(b, lib[i].id); sb_str(b, ",\"type\":"); sb_json(b, lib[i].type); sb_str(b, ",\"name\":"); sb_json(b, lib[i].name); sb_str(b, "}"); }
  sb_str(b, "]");
  pl_give(mx);
}
