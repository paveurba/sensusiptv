/* library.c - what is on the server, made small for the screens: they get only what they show. The paths that go back and forth are the
 * server's own ("key" of a list, a title or a picture). */
#include "app.h"
#include "platform/platform.h"
#include "media/cover.h"

/* what no list here shows, and what makes most of an answer's size */
#define LESS "excludeElements=Media,Genre,Role,Image,Director,Country,Writer,Guid,UltraBlurColors,Producer,Collection,Mood,Style,Similar&excludeFields=summary,tagline"

static const char *text_of(js_node *o, const char *key)     /* of a text or a number */
{
  js_node *n = js_get(o, key);
  return n && (n->type == JS_STR || n->type == JS_NUM) && n->str ? n->str : "";
}
static void put(st_buf *b, const char *key, const char *v) { if (*v) { sb_fmt(b, ",\"%s\":", key); sb_json(b, v); } }
static void put_n(st_buf *b, const char *key, u32 v) { if (v) sb_fmt(b, ",\"%s\":%u", key, v); }

static void item(st_buf *b, js_node *m)
{
  const char *t = js_str(m, "type", ""), *img = js_str(m, "thumb", "");
  if (!*img) img = js_str(m, "composite", "");
  sb_str(b, "{\"k\":"); sb_json(b, text_of(m, "ratingKey"));
  put(b, "t", *t ? t : "dir"); put(b, "n", js_str(m, "title", "")); put(b, "path", *js_str(m, "fastKey", "") ? js_str(m, "fastKey", "") : js_str(m, "key", ""));
  put(b, "p", js_str(m, "parentTitle", "")); put(b, "g", js_str(m, "grandparentTitle", "")); put(b, "pk", text_of(m, "parentRatingKey")); put(b, "gk", text_of(m, "grandparentRatingKey"));
  put(b, "img", img); put(b, "pimg", js_str(m, "parentThumb", "")); put(b, "gimg", js_str(m, "grandparentThumb", ""));
  put(b, "pt", js_str(m, "playlistType", "")); put(b, "who", js_str(m, "originalTitle", ""));
  put_n(b, "i", js_num(m, "index", 0)); put_n(b, "pi", js_num(m, "parentIndex", 0)); put_n(b, "y", js_num(m, "year", js_num(m, "parentYear", 0)));
  put_n(b, "d", js_num(m, "duration", 0)); put_n(b, "o", js_num(m, "viewOffset", 0)); put_n(b, "v", js_num(m, "viewCount", 0));
  put_n(b, "lc", js_num(m, "leafCount", 0)); put_n(b, "vc", js_num(m, "viewedLeafCount", 0)); put_n(b, "cc", js_num(m, "childCount", 0));
  sb_str(b, "}");
}

static u32 items(st_buf *b, js_node *from, u32 most)   /* of a container: its titles and folders */
{
  static const char *const WHERE[] = { "Metadata", "Directory" };
  u32 n = 0, k;
  sb_str(b, "[");
  for (k = 0; k < 2; k++) {
    js_node *m = js_get(from, WHERE[k]);
    for (m = m ? m->child : 0; m && n < most; m = m->next) {
      const char *t = js_str(m, "type", "");
      if (m->type != JS_OBJ || st_eq(t, "photo") || st_eq(t, "photoalbum") || st_eq(t, "clip") || !*js_str(m, "title", "")) continue;
      if (n++) sb_str(b, ",");
      item(b, m);
    }
  }
  sb_str(b, "]");
  return n;
}

typedef struct { st_buf text; js_arena a; js_node *box; } reply;
static const char *ask(hc *c, const char *path, reply *r)       /* 0: r is to be let go with done() */
{
  u32 s;
  js_node *j;
  memset(r, 0, sizeof *r);
  s = pm_ask(c, "GET", path, 0, &r->text, 6u << 20);
  if (s != 200) { sb_free(&r->text); return pm_why(c, s); }
  j = js_parse(r->text.p, r->text.len, &r->a);
  if (!j || !(r->box = js_get(j, "MediaContainer"))) { js_free(&r->a); sb_free(&r->text); return "The server's answer cannot be read."; }
  return 0;
}
static void done(reply *r) { js_free(&r->a); sb_free(&r->text); }

static void hubs(st_buf *out, js_node *box, int search)
{
  js_node *h = js_get(box, "Hub");
  u32 n = 0;
  sb_str(out, "{\"ok\":true,\"hubs\":[");
  for (h = h ? h->child : 0; h; h = h->next) {
    const char *t = js_str(h, "type", "");
    u32 before = out->len, size;
    if (!js_num(h, "size", 0) || st_eq(t, "photo") || st_eq(t, "clip") || (search && !st_eq(t, "movie") && !st_eq(t, "show") && !st_eq(t, "season") && !st_eq(t, "episode") && !st_eq(t, "artist") && !st_eq(t, "album") && !st_eq(t, "track") && !st_eq(t, "collection") && !st_eq(t, "playlist"))) continue;
    if (n) sb_str(out, ",");
    sb_str(out, "{\"name\":"); sb_json(out, js_str(h, "title", "")); sb_str(out, ",\"type\":"); sb_json(out, t);
    sb_str(out, ",\"path\":"); sb_json(out, js_bool(h, "more", 0) ? js_str(h, "key", "") : "");
    sb_str(out, ",\"items\":");
    size = items(out, h, 24);
    sb_str(out, "}");
    if (size) n++; else if (!out->failed) { out->len = before; out->p[before] = 0; }      /* nothing in it that we show */
  }
  sb_str(out, "]}");
}

const char *lib_home(hc *c, st_buf *out)
{
  reply r;
  const char *e = ask(c, "/hubs/promoted?count=12&" LESS, &r);
  if (e) return e;
  hubs(out, r.box, 0);
  done(&r);
  return 0;
}

const char *lib_search(hc *c, const char *words, st_buf *out)
{
  reply r;
  st_buf p;
  const char *e;
  sb_init(&p);
  sb_str(&p, "/hubs/search?limit=12&" LESS "&query="); sb_url(&p, words);
  e = p.failed ? "Not enough memory." : ask(c, p.p, &r);
  sb_free(&p);
  if (e) return e;
  hubs(out, r.box, 1);
  done(&r);
  return 0;
}

const char *lib_list(hc *c, const char *path, u32 start, u32 size, st_buf *out)
{
  reply r;
  st_buf p;
  const char *e;
  if (path[0] != '/') return "There is nothing at that address.";
  sb_init(&p);
  sb_str(&p, path); sb_str(&p, st_find(path, "?") ? "&" : "?");
  sb_fmt(&p, LESS "&X-Plex-Container-Start=%u&X-Plex-Container-Size=%u", start, size);
  e = p.failed ? "Not enough memory." : ask(c, p.p, &r);
  sb_free(&p);
  if (e) return e;
  sb_fmt(out, "{\"ok\":true,\"total\":%u,\"start\":%u,\"name\":", js_num(r.box, "totalSize", js_num(r.box, "size", 0)), js_num(r.box, "offset", start));
  sb_json(out, js_str(r.box, "title2", js_str(r.box, "title1", ""))); sb_str(out, ",\"items\":");
  items(out, r.box, size);
  sb_str(out, "}");
  done(&r);
  return 0;
}

static void names(st_buf *b, const char *key, js_node *m, const char *list, u32 most)
{
  js_node *n = js_get(m, list);
  u32 i = 0;
  sb_fmt(b, ",\"%s\":\"", key);
  for (n = n ? n->child : 0; n && i < most; n = n->next, i++) {
    st_buf t;
    sb_init(&t); sb_json(&t, js_str(n, "tag", ""));
    if (i) sb_str(b, ", ");
    if (t.len > 2) sb_add(b, t.p + 1, t.len - 2);
    sb_free(&t);
  }
  sb_str(b, "\"");
}

const char *lib_item(hc *c, const char *id, st_buf *out)
{
  reply r;
  char p[120];
  const char *e;
  js_node *m, *f, *s;
  u32 n = 0;
  st_fmt(p, sizeof p, "/library/metadata/%s?skipRefresh=1", id);
  if ((e = ask(c, p, &r)) != 0) return e;
  m = js_get(r.box, "Metadata"); m = m ? m->child : 0;
  if (!m) { done(&r); return "That is not on your server any more."; }
  sb_str(out, "{\"ok\":true,\"item\":"); item(out, m);
  if (!out->failed) out->p[--out->len] = 0;            /* there is more to come before its } */
  put(out, "about", js_str(m, "summary", "")); put(out, "rated", js_str(m, "contentRating", "")); put(out, "studio", js_str(m, "studio", ""));
  { double v = js_real(m, "audienceRating", js_real(m, "rating", 0)); if (v > 0) { sb_str(out, ",\"score\":\""); sb_real(out, v, 1); sb_str(out, "\""); } }
  names(out, "genres", m, "Genre", 3); names(out, "cast", m, "Role", 4); names(out, "by", m, "Director", 2);
  f = js_get(m, "Media"); f = f ? f->child : 0;
  if (f) {
    put(out, "size", js_str(f, "videoResolution", ""));
    f = js_get(f, "Part"); f = f ? f->child : 0;
    put(out, "part", text_of(f, "id"));
    sb_str(out, ",\"streams\":[");
    for (s = js_get(f, "Stream"), s = s ? s->child : 0; s; s = s->next) {
      u32 t = js_num(s, "streamType", 0);
      if (t != 2 && t != 3) continue;
      sb_fmt(out, "%s{\"kind\":%u,\"id\":%u,\"on\":%d,\"name\":", n++ ? "," : "", t, js_num(s, "id", 0), js_bool(s, "selected", 0));
      sb_json(out, js_str(s, "displayTitle", "")); sb_str(out, "}");
    }
    sb_str(out, "]");
  }
  sb_str(out, "}}");
  done(&r);
  return 0;
}

const char *lib_watched(hc *c, const char *id, int on)
{
  char p[160];
  u32 s;
  st_fmt(p, sizeof p, "/:/%s?identifier=com.plexapp.plugins.library&key=%s", on ? "scrobble" : "unscrobble", id);
  s = pm_ask(c, "GET", p, 0, 0, 65536);
  return s == 200 ? 0 : pm_why(c, s);
}

/* ---- pictures: the last ones are kept as they came, so that going back to a page costs nothing ---- */
#define KEPT 160
#define KEPT_BYTES (4u << 20)
static struct { u32 key, key2, n, used; u8 *p; } kept[KEPT];
static u32 kept_bytes, kept_tick;

static u32 name_of(const char *path, u32 h, int w, int hi) { for (; *path; path++) h = (h ^ (u8)*path) * 16777619u; h = (h ^ (u32)w) * 16777619u; return (h ^ (u32)hi) * 16777619u; }
static void drop(u32 i) { kept_bytes -= kept[i].n; pl_free(kept[i].p); memset(&kept[i], 0, sizeof kept[i]); }
void lib_forget(void) { u32 i; pl_lock(); for (i = 0; i < KEPT; i++) if (kept[i].p) drop(i); pl_unlock(); }

static u8 *keep_find(u32 a, u32 b, u32 *n)             /* a copy */
{
  u32 i;
  u8 *r = 0;
  pl_lock();
  for (i = 0; i < KEPT; i++) if (kept[i].p && kept[i].key == a && kept[i].key2 == b) {
    kept[i].used = ++kept_tick;
    if ((r = pl_alloc(kept[i].n)) != 0) { memcpy(r, kept[i].p, kept[i].n); *n = kept[i].n; }
    break;
  }
  pl_unlock();
  return r;
}
static void keep_put(u32 a, u32 b, const u8 *p, u32 n)
{
  u32 i, at, old;
  u8 *q = n <= 200000 ? pl_alloc(n) : 0;
  if (!q) return;
  memcpy(q, p, n);
  pl_lock();
  for (;;) {                                           /* the one not looked at for longest goes */
    at = KEPT; old = KEPT;
    for (i = 0; i < KEPT; i++) if (!kept[i].p) at = i; else if (old == KEPT || kept[i].used < kept[old].used) old = i;
    if (at < KEPT && kept_bytes + n <= KEPT_BYTES) break;
    drop(old);
  }
  kept[at].key = a; kept[at].key2 = b; kept[at].p = q; kept[at].n = n; kept[at].used = ++kept_tick; kept_bytes += n;
  pl_unlock();
}

const char *lib_cover(hc *c, const char *path, int w, int h, st_buf *out)
{
  u32 a, b, n = 0, s;
  u8 *p;
  int bad;
  if (path[0] != '/' || w < 8 || h < 8 || w > 800 || h > 800) return "There is no such picture.";
  a = name_of(path, 2166136261u + pm_serial(), w, h); b = name_of(path, 0x9E3779B9u, h, w);
  p = keep_find(a, b, &n);
  if (!p) {
    st_buf q, t;
    sb_init(&q); sb_init(&t);
    sb_fmt(&q, "/photo/:/transcode?width=%d&height=%d&minSize=1&upscale=1&format=jpg&quality=80&url=", w, h); sb_url(&q, path);
    s = q.failed ? 0 : pm_ask(c, "GET", q.p, "Accept: image/jpeg\r\n", &t, 1u << 20);
    sb_free(&q);
    if (s != 200 || !t.len) { sb_free(&t); return pm_why(c, s); }
    keep_put(a, b, (u8 *)t.p, t.len);
    bad = cover_png((u8 *)t.p, t.len, w, h, out);
    sb_free(&t);
  } else { bad = cover_png(p, n, w, h, out); pl_free(p); }
  return bad ? "This picture cannot be read." : 0;
}
