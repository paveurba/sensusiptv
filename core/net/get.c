/* get.c - addresses of playlists and pieces: put together, and asked for, wherever they lead. */
#include "util/util.h"
#include "platform/platform.h"
#include "net/net.h"

/* "/a/b/../c/./d?x" is "/a/c/d?x"; p: where the path begins */
static void undot(char *p)
{
  char *from = p, *to = p;
  while (*from == '/') {
    char *e = from + 1;
    u32 n;
    while (*e && *e != '/' && *e != '?' && *e != '#') e++;
    n = (u32)(e - from);
    if (n == 2 && from[1] == '.') { if (*e != '/') *to++ = '/'; }
    else if (n == 3 && from[1] == '.' && from[2] == '.') { while (to > p && *--to != '/') {} if (*e != '/') *to++ = '/'; }
    else { memmove(to, from, n); to += n; }
    from = e;
  }
  memmove(to, from, st_len(from) + 1);
}

int url_join(const char *base, const char *ref, char *out, u32 cap)
{
  u32 n = 0, host, last;
  if (st_istarts(ref, "http://") || st_istarts(ref, "https://")) { st_copy(out, cap, ref); return st_len(ref) < cap ? 0 : -1; }
  while (base[n] && base[n] != ':') n++;
  if (base[n] != ':' || base[n + 1] != '/' || base[n + 2] != '/') return -1;
  host = 0;
  if (ref[0] == '/' && ref[1] == '/') last = n + 1;
  else {
    for (host = n + 3; base[host] && base[host] != '/' && base[host] != '?' && base[host] != '#'; host++) {}
    last = host;
    if (ref[0] == '?') while (base[last] && base[last] != '?' && base[last] != '#') last++;
    else if (ref[0] != '/') for (n = host; base[n] && base[n] != '?' && base[n] != '#'; n++) if (base[n] == '/') last = n + 1;
  }
  if (!ref[0] || ref[0] == '#') { st_copy(out, cap, base); return st_len(base) < cap ? 0 : -1; }
  if (last + st_len(ref) + 2 > cap) return -1;
  memmove(out, base, last);
  if (ref[0] != '/' && (ref[0] == '?' ? last == host : out[last - 1] != '/')) out[last++] = '/';
  st_copy(out + last, cap - last, ref);
  if (host) undot(out + host);
  return 0;
}

int hc_get(hc *c, const char *url, char *at, u32 cap)
{
  int hops;
  char *next = pl_alloc(HC_URL);
  if (!next) { st_copy(c->err, sizeof c->err, "out of memory"); return -1; }
  st_copy(at, cap, url);
  for (hops = 0; hops < 6; hops++) {
    const char *p = at;
    u32 n;
    if (hc_to(c, at)) break;
    p = st_find(at, "://");
    for (p += 3; *p && *p != '/' && *p != '?' && *p != '#'; p++) {}
    if (*p == '/') st_copy(next, HC_URL, p); else { st_copy(next, HC_URL, "/"); st_cat(next, HC_URL, *p == '?' ? p : ""); }
    for (n = 0; next[n]; n++) {                        /* nothing in an address may end the line of the request */
      if (next[n] == '#') { next[n] = 0; break; }
      if ((u8)next[n] <= ' ') { st_copy(c->err, sizeof c->err, "this address cannot be read"); pl_free(next); return -1; }
    }
    if (hc_request(c, "GET", next, 0)) break;
    if (c->status != 301 && c->status != 302 && c->status != 303 && c->status != 307 && c->status != 308) { pl_free(next); return 0; }
    st_copy(next, HC_URL, c->location);
    hc_close(c);
    if (!next[0] || url_join(at, next, at, cap)) { st_copy(c->err, sizeof c->err, "the server points to an address that cannot be read"); break; }
  }
  if (hops == 6) st_copy(c->err, sizeof c->err, "the server points from one address to the next without end");
  pl_free(next);
  return -1;
}
