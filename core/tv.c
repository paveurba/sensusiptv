/* tv.c - the channels: a playlist (M3U) from an address or a USB stick, kept in the data folder so that it is there at once at the next start.
 *
 * The app brings no channels of its own. A playlist usually has a key of its owner in each address, so neither addresses nor names of
 * channels go to the log. */
#include "app.h"
#include "platform/platform.h"

#define LIST_MOST (6u << 20)
#define CHANNELS 40000
#define GROUPS 250
#define FAV_MOST 300
static const char FAV[] = "*";                        /* the group of the favourites */

typedef struct { const char *n, *g, *u; } entry;      /* into text */
typedef struct { char *text; entry *c; u32 n; struct { const char *g; u32 n; } group[GROUPS]; u32 groups; } table;

static pl_mutex mx, putting;                          /* putting: held while a playlist takes the place of another, with its files */
static u32 choice;                                    /* changes when the user takes another playlist: one that is still on its way is dropped */
static table now;
static u32 serial = 1;                                /* changes with the table */
static char source[URL_MOST], why[200], from[20];     /* from: "usb" or "url" */
static volatile int wanted, busy;                     /* the loader's: to fetch it, and that it does */
static char *fav[FAV_MOST]; static u32 favs;          /* names of channels: the addresses change with the subscription */

/* ---- reading a playlist ---- */
static char *trim(char *s)
{
  u32 n;
  while (*s == ' ' || *s == '\t') s++;
  for (n = st_len(s); n && (u8)s[n - 1] <= ' '; ) s[--n] = 0;
  return s;
}

/* 0: nothing in it. text now belongs to the table, or is freed */
static int read_list(char *text, table *t)
{
  char *l = text, *e, *name = 0, *group = 0;
  u32 room = 0, i;
  memset(t, 0, sizeof *t);
  if ((u8)l[0] == 0xEF && (u8)l[1] == 0xBB && (u8)l[2] == 0xBF) l += 3;
  for (e = l; *e; e++) if (e == l || e[-1] == '\n' || e[-1] == '\r') { while (*e == ' ' || *e == '\t') e++; if (st_istarts(e, "http")) room++; if (!*e) break; }
  if (room > CHANNELS) { room = CHANNELS; pl_log("tv: only the first %u channels are taken", room); }
  t->text = text;
  t->c = room ? pl_alloc(room * sizeof *t->c) : 0;
  for (; t->c && *l; l = e) {
    for (e = l; *e && *e != '\n' && *e != '\r'; e++) {}
    while (*e == '\n' || *e == '\r') *e++ = 0;
    l = trim(l);
    if (st_istarts(l, "#EXTINF:")) {
      int quoted = 0;
      char *p;
      name = group = 0;
      for (p = l; *p && (quoted || *p != ','); p++) if (*p == '"') quoted = !quoted;
      if (!*p) for (p = l; *p && *p != ','; p++) {}   /* a quote that never ends */
      if (*p) { *p = 0; name = trim(p + 1); }
      if ((p = (char *)st_find(l, "group-title=\"")) != 0) { group = p + 13; for (p = group; *p && *p != '"'; p++) {} *p = 0; group = trim(group); }
    } else if (st_istarts(l, "#EXTGRP:")) { if (!group || !*group) group = trim(l + 8); }
    else if (*l && *l != '#') {
      char *p;
      if ((st_istarts(l, "http://") || st_istarts(l, "https://")) && t->n < room) {
        for (p = l; *p && *p != '|' && (u8)*p > ' '; p++) {}      /* "|User-Agent=..." is for other players */
        *p = 0;
        if (st_len(l) < URL_MOST) { t->c[t->n].u = l; t->c[t->n].n = name && *name ? name : "Channel"; t->c[t->n].g = group && *group ? group : "Other"; t->n++; }
      }
      name = group = 0;
    }
  }
  for (i = 0; i < t->n; i++) {
    u32 k;
    for (k = 0; k < t->groups && !st_eq(t->group[k].g, t->c[i].g); k++) {}
    if (k == t->groups) { if (k == GROUPS) { k--; t->c[i].g = t->group[k].g; } else { t->group[k].g = t->c[i].g; t->groups++; } }
    t->group[k].n++;
    t->c[i].g = t->group[k].g;                         /* the same text for all: comparing the pointers does */
  }
  if (!t->n) { pl_free(t->c); pl_free(text); memset(t, 0, sizeof *t); }
  return t->n != 0;
}

static int take_list(char *text)                       /* 1: it is the one that is shown now */
{
  table t, old;
  if (!text || !read_list(text, &t)) return 0;
  pl_take(mx);
  old = now; now = t; serial++;
  pl_give(mx);
  pl_free(old.text); pl_free(old.c);
  pl_log("tv: %u channels in %u groups", t.n, t.groups);
  return 1;
}

/* the text of a playlist: shown, and kept for the next start */
static const char *new_list(const char *p, u32 n, const char *where)
{
  char path[340], *copy = pl_alloc(n + 2);
  if (!copy) return "Not enough memory.";
  memcpy(copy, p, n);
  if (!take_list(copy)) return "There are no channels in this playlist.";
  st_fmt(path, sizeof path, "%s\\playlist.m3u", g_data);
  if (pl_write_all(path, p, n)) pl_log("tv: the playlist cannot be kept");
  st_copy(from, sizeof from, where);
  return 0;
}

/* ---- fetching it ---- */
static void say(const char *t) { pl_take(mx); st_copy(why, sizeof why, t); pl_give(mx); }

static void fetch(void)
{
  static hc c;
  static char url[URL_MOST], at[HC_URL], t[200];
  st_buf b;
  u32 mine;
  const char *e = 0;
  hc_init(&c, 20000, 0, 0);
  sb_init(&b);
  pl_take(mx); st_copy(url, sizeof url, source); mine = choice; pl_give(mx);
  if (!url[0]) return;
  if (hc_get(&c, url, at, sizeof at)) { st_fmt(t, sizeof t, "The playlist cannot be fetched: %s.", c.err); e = t; }
  else if (c.status != 200) { st_fmt(t, sizeof t, "The playlist cannot be fetched: the server says %u.", c.status); e = t; }
  else if (hc_body(&c, &b, LIST_MOST)) { st_fmt(t, sizeof t, "The playlist cannot be fetched: %s.", c.err); e = t; }
  hc_close(&c);
  pl_take(putting);
  if (mine != choice) { pl_give(putting); sb_free(&b); pl_log("tv: another playlist was chosen meanwhile"); return; }
  if (!e) e = new_list(b.p, b.len, "url");
  pl_log("tv: playlist fetched: %s", e ? "no" : "yes");      /* the reason may name something */
  say(e ? e : "");
  pl_give(putting);
  sb_free(&b);
}

static void loader(void *unused)
{
  (void)unused;
  for (;;) {
    if (!wanted) { pl_sleep(100); continue; }
    wanted = 0; busy = 1;
    fetch();
    busy = 0;
  }
}

/* ---- favourites ---- */
static int is_fav(const char *n) { u32 i; for (i = 0; i < favs; i++) if (st_eq(fav[i], n)) return 1; return 0; }
static char *copy_of(const char *s) { char *p = pl_alloc(st_len(s) + 1); if (p) memcpy(p, s, st_len(s) + 1); return p; }

void tv_start(void)
{
  char p[340], *t, *l, *e;
  mx = pl_mutex_new(); putting = pl_mutex_new();
  if ((t = store_read("source.txt")) != 0) { store_get(t, "url", source, sizeof source); pl_free(t); }
  if ((t = store_read("favourites.txt")) != 0) {
    for (l = t; *l && favs < FAV_MOST; l = e) {
      for (e = l; *e && *e != '\n' && *e != '\r'; e++) {}
      while (*e == '\n' || *e == '\r') *e++ = 0;
      if (*l && (fav[favs] = copy_of(l)) != 0) favs++;
    }
    pl_free(t);
  }
  st_fmt(p, sizeof p, "%s\\playlist.m3u", g_data);
  take_list(pl_read_all(p, 0, LIST_MOST));
  if (source[0]) wanted = 1;
  pl_thread(loader, 0);
}

const char *tv_favourite(u32 k, u32 s, int on)
{
  st_buf b;
  u32 i;
  const char *e = 0;
  pl_take(mx);
  if (s != serial || k >= now.n) e = "The list has changed. Please choose again.";
  else if (on && !is_fav(now.c[k].n)) { if (favs == FAV_MOST) e = "There are too many favourites."; else if ((fav[favs] = copy_of(now.c[k].n)) != 0) favs++; }
  else if (!on) for (i = 0; i < favs; i++) if (st_eq(fav[i], now.c[k].n)) { pl_free(fav[i]); memmove(fav + i, fav + i + 1, (favs - i - 1) * sizeof *fav); favs--; i--; }
  sb_init(&b);
  for (i = 0; i < favs; i++) { sb_str(&b, fav[i]); sb_str(&b, "\n"); }
  if (!e && store_write("favourites.txt", &b)) e = "It cannot be saved.";
  sb_free(&b);
  pl_give(mx);
  return e;
}

/* ---- where it comes from ---- */
const char *tv_source(const char *url)
{
  char full[URL_MOST];
  st_buf b;
  int bad;
  const char *p;
  while (*url == ' ') url++;
  full[0] = 0;
  if (*url && !st_find(url, "://")) st_copy(full, sizeof full, "https://");
  if (st_len(url) + 10 >= sizeof full) return "This address is too long.";
  st_cat(full, sizeof full, url);
  if (*url && !st_istarts(full, "http://") && !st_istarts(full, "https://")) return "The address has to begin with http:// or https://.";
  for (p = full; *p; p++) if ((u8)*p <= ' ') return "There is a space in the address.";
  sb_init(&b);
  sb_fmt(&b, "url %s\n", full);
  pl_take(putting);
  bad = store_write("source.txt", &b);
  sb_free(&b);
  if (bad) { pl_give(putting); return "It cannot be saved."; }
  pl_take(mx); choice++; st_copy(source, sizeof source, full); why[0] = 0; pl_give(mx);
  pl_give(putting);
  if (full[0]) { busy = 1; wanted = 1; }
  return 0;
}
const char *tv_refresh(void) { if (!source[0]) return "There is no address to fetch it from."; busy = 1; wanted = 1; return 0; }

typedef struct { char dir[40], path[340]; } stick;
static int ends(const char *s, const char *with) { u32 n = st_len(s), k = st_len(with); return n >= k && st_ieq(s + n - k, with); }
static void on_file(void *ctx, const char *name, int isdir)
{
  stick *s = ctx;
  if (isdir || s->path[0] || name[0] == '.' || !(ends(name, ".m3u") || ends(name, ".m3u8")) || st_len(name) > 250) return;
  st_fmt(s->path, sizeof s->path, "%s\\%s", s->dir, name);
}
static void on_drive(void *ctx, const char *name, int isdir)      /* a USB stick is \UH and a number */
{
  stick *s = ctx;
  const char *p = name + 2;
  if (!isdir || s->path[0] || !st_starts(name, "UH") || !*p || st_len(name) > 20) return;
  for (; *p; p++) if (!st_isdigit(*p)) return;
  st_fmt(s->dir, sizeof s->dir, "\\%s", name);
  pl_list(s->dir, on_file, s);
}
const char *tv_usb(void)
{
  stick *s = pl_alloc(sizeof *s);
  const char *e;
  char *t = 0;
  u32 n = 0;
  if (!s) return "Not enough memory.";
  pl_take(putting);
  pl_list("", on_drive, s);
  if (!s->dir[0]) e = "There is no USB stick.";
  else if (!s->path[0]) e = "There is no .m3u or .m3u8 file on the USB stick. It has to be outside of any folder.";
  else if (!(t = pl_read_all(s->path, &n, LIST_MOST))) e = "The file on the USB stick cannot be read.";
  else e = new_list(t, n, "usb");
  pl_free(t); pl_free(s);
  if (!e) { st_buf b; sb_init(&b); store_write("source.txt", &b); sb_free(&b); pl_take(mx); choice++; source[0] = 0; why[0] = 0; pl_give(mx); }      /* or the address would bring back the old one */
  pl_give(putting);
  return e;
}

/* takes out of the log what is nobody's business: network addresses, and what lay in memory at a crash. The new length */
static u32 unnamed(char *t)
{
  char *from = t, *to = t;
  while (*from) {
    char *e = from;
    while (*e && *e != '\n') e++;
    if (*e) *e++ = 0;
    if (!st_find(from, "[crash] stack") && !st_find(from, "[crash] r0")) {
      while (*from) {
        char *p = from;
        int dots = 0;
        while (st_isdigit(*p) || (*p == '.' && st_isdigit(p[1]))) dots += *p++ == '.';
        if (dots == 3) { *to++ = '#'; from = p; }
        else if (p > from) { memmove(to, from, (u32)(p - from)); to += p - from; from = p; }
        else *to++ = *from++;
      }
      *to++ = '\n';
    }
    from = e;
  }
  *to = 0;
  return (u32)(to - t);
}

const char *tv_report(void)
{
  stick *s = pl_alloc(sizeof *s);
  char p[340], *t = 0;
  const char *e = 0;
  u32 n = 0;
  if (!s) return "Not enough memory.";
  pl_log("report: version " ST_VERSION ", settings: quality %d, decoder %d, stands %d, zoom %d", g_set.quality, g_set.decoder, g_set.stands, g_set.zoom);
  pl_list("", on_drive, s);
  st_fmt(p, sizeof p, "%s\\app.log", g_data);
  if (!s->dir[0]) e = "There is no USB stick.";
  else if (!(t = pl_read_all(p, &n, 2u << 20))) e = "The report cannot be read.";
  else { n = unnamed(t); st_fmt(p, sizeof p, "%s\\UpaTV-report.txt", s->dir); if (pl_write_all(p, t, n)) e = "The report cannot be written to the USB stick."; }
  pl_free(t); pl_free(s);
  return e;
}

/* ---- looking for a name: small letters, and those of Latvian, Lithuanian and Estonian without their marks ---- */
static u32 next_letter(const char **s)
{
  static const char PLAIN[] = "aaaaaaccccccccddddeeeeeeeeeegggggggghhhhiiiiiiiiiiiijjkkkllllllllllnnnnnnnnnoooooooorrrrrrssssssssttttttuuuuuuuuuuuuwwyyyzzzzzzs";      /* U+0100 to U+017F */
  const u8 *p = (const u8 *)*s;
  u32 c = *p++;
  if (c >= 0xC0 && c < 0xE0 && (*p & 0xC0) == 0x80) c = (c & 31) << 6 | (*p++ & 63);
  else if (c >= 0xE0) while ((*p & 0xC0) == 0x80) c = c << 6 | (*p++ & 63);
  *s = (const char *)p;
  if (c >= 'A' && c <= 'Z') return c + 32;
  if (c >= 0x100 && c < 0x180) return (u8)PLAIN[c - 0x100];
  if (c >= 0xC0 && c < 0xDF && c != 0xD7) c += 32;
  if (c == 0xE4) return 'a';
  if (c == 0xF5 || c == 0xF6) return 'o';
  if (c == 0xFC) return 'u';
  if (c >= 0x410 && c < 0x430) return c + 32;
  return c == 0x401 ? 0x451 : c;
}
static int has(const char *name, const char *words)    /* each of the words is somewhere in it */
{
  while (*words) {
    const char *w, *n;
    int found = 0;
    while (*words == ' ') words++;
    if (!*words) break;
    for (n = name; *n && !found; next_letter(&n)) {
      const char *a = n;
      for (w = words; *w && *w != ' ' && *a; ) { const char *x = w, *y = a; if (next_letter(&x) != next_letter(&y)) break; w = x; a = y; }
      found = !*w || *w == ' ';
    }
    if (!found) return 0;
    while (*words && *words != ' ') words++;
  }
  return 1;
}

static int belongs(u32 i, const char *group, const char *words)      /* under the lock */
{
  if (*group) { if (st_eq(group, FAV)) { if (!is_fav(now.c[i].n)) return 0; } else if (!st_eq(group, now.c[i].g)) return 0; }
  return !*words || has(now.c[i].n, words);
}

/* ---- for the screens ---- */
void tv_json(st_buf *b)
{
  pl_take(mx);
  sb_fmt(b, "\"phase\":\"%s\",\"serial\":%u,\"channels\":%u,\"favourites\":%u,\"from\":\"%s\",\"busy\":%s,\"why\":", now.n ? "ready" : busy || wanted ? "loading" : "empty", serial, now.n, favs, from, busy || wanted ? "true" : "false");
  sb_json(b, why); sb_str(b, ",\"source\":"); sb_json(b, source);
  pl_give(mx);
}

const char *tv_groups(st_buf *b)
{
  u32 i, n = 0;
  pl_take(mx);
  for (i = 0; i < now.n; i++) n += (u32)is_fav(now.c[i].n);
  sb_fmt(b, "{\"ok\":true,\"serial\":%u,\"favourites\":%u,\"groups\":[", serial, n);
  for (i = 0; i < now.groups; i++) { sb_str(b, i ? ",{\"g\":" : "{\"g\":"); sb_json(b, now.group[i].g); sb_fmt(b, ",\"n\":%u}", now.group[i].n); }
  sb_str(b, "]}");
  pl_give(mx);
  return 0;
}

const char *tv_list(const char *group, const char *words, u32 start, u32 size, st_buf *b)
{
  u32 i, n = 0;
  if (size > 200) size = 200;
  pl_take(mx);
  sb_fmt(b, "{\"ok\":true,\"serial\":%u,\"items\":[", serial);
  for (i = 0; i < now.n; i++) {
    if (!belongs(i, group, words)) continue;
    if (n >= start && n - start < size) { sb_fmt(b, "%s{\"k\":%u,\"n\":", n > start ? "," : "", i); sb_json(b, now.c[i].n); sb_str(b, ",\"g\":"); sb_json(b, now.c[i].g); sb_fmt(b, ",\"f\":%d}", is_fav(now.c[i].n)); }
    n++;
  }
  sb_fmt(b, "],\"total\":%u}", n);
  pl_give(mx);
  return 0;
}

int tv_queue(u32 k, u32 s, const char *group, const char *words, channel *to, int most, int *at, const char **e)
{
  u32 i, before = 0, skip, n = 0;
  int got = 0;
  *e = 0;
  pl_take(mx);
  if (s != serial || k >= now.n) *e = "The list has changed. Please choose again.";
  else {
    if (!belongs(k, group, words)) group = words = "";
    for (i = 0; i < k; i++) before += (u32)belongs(i, group, words);
    skip = before > (u32)most / 2 ? before - (u32)most / 2 : 0;
    *at = (int)(before - skip);
    for (i = 0; i < now.n && got < most; i++) {
      if (!belongs(i, group, words) || n++ < skip) continue;
      st_copy(to[got].n, sizeof to->n, now.c[i].n); st_copy(to[got].g, sizeof to->g, now.c[i].g); st_copy(to[got].url, sizeof to->url, now.c[i].u); got++;
    }
  }
  pl_give(mx);
  return got;
}
