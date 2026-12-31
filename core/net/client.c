/* client.c - HTTPS on BearSSL (the connection as in Homebrew, Weather and Lichess, which work in the car).
 *
 * A server at somebody's home is reached under a name such as 1-2-3-4.<letters>.plex.direct, for which it has a proper certificate;
 * the address is in the name, so no name server is asked. Certificates are checked against cacert.pem and the host's name.
 * Neither names nor addresses go to the log: any app on the unit can read that. */
#include "util/util.h"
#include "platform/platform.h"
#include "net/net.h"
#include "net/roots.h"

static int g_plain;
static volatile int g_as_443;                         /* 1: this unit lets us out only when the usual port is registered */

void hc_plain(int on) { g_plain = on; }

void hc_init(hc *c, u32 patience, int (*stopped)(void *), void *ctx)
{
  memset(c, 0, sizeof *c);
  c->sock = -1; c->patience = patience; c->connect_ms = 12000; c->stopped = stopped; c->ctx = ctx;
}

int hc_to(hc *c, const char *base)
{
  char host[200];
  u32 n = 0, port = 443;
  int plain = 0;
  if (st_starts(base, "https://")) base += 8;
  else if (g_plain && st_starts(base, "http://")) { base += 7; plain = 1; port = 80; }
  else { st_copy(c->err, sizeof c->err, "this address is not a secure one"); return -1; }
  while (*base && *base != ':' && *base != '/' && n + 1 < sizeof host) host[n++] = *base++;
  host[n] = 0;
  if (*base == ':') for (base++, port = 0; st_isdigit(*base) && port < 65536; base++) port = port * 10 + (u32)(*base - '0');
  if (!n || (*base && *base != '/') || !port || port > 65535) { st_copy(c->err, sizeof c->err, "this address cannot be read"); return -1; }
  if (c->sock >= 0 && (!st_ieq(host, c->host) || port != c->port || plain != c->plain)) hc_close(c);
  st_copy(c->host, sizeof c->host, host); c->port = (u16)port; c->plain = plain;
  return 0;
}

/* the address in a name of plex.direct, "1-2-3-4.", as text */
static int direct(const char *host, char *out, u32 cap)
{
  u32 n = 0, dots = 0;
  if (!st_find(host, ".plex.direct")) return 0;
  for (; *host && *host != '.' && n + 1 < cap; host++) {
    if (*host == '-') { out[n++] = '.'; dots++; }
    else if (st_isdigit(*host)) out[n++] = *host;
    else return 0;
  }
  out[n] = 0;
  return dots == 3;
}

void hc_close(hc *c)
{
  if (c->sock >= 0) pl_closesock(c->sock);
  if (c->counted) { c->counted = 0; permit_closed(); }
  pl_free(c->sc); pl_free(c->xc); pl_free(c->iobuf);
  c->sock = -1; c->sc = 0; c->xc = 0; c->iobuf = 0; c->pos = c->len = 0; c->used = 0;
}

static int halted(hc *c) { return c->stopped && c->stopped(c->ctx); }

static int low_read(void *ctx, unsigned char *buf, size_t len)
{
  hc *c = ctx;
  int r;
  do r = halted(c) ? -1 : pl_recv(c->sock, buf, (u32)len, 250);
  while (r == -2 && pl_ticks() - c->heard < c->patience);
  if (r > 0) c->heard = pl_ticks();
  return r > 0 ? r : -1;
}

static int low_write(void *ctx, const unsigned char *buf, size_t len) { return pl_send(((hc *)ctx)->sock, buf, (u32)len) ? -1 : (int)len; }

static int broken(hc *c, const char *when)
{
  int e = c->sc ? br_ssl_engine_last_error(&c->sc->eng) : 0;
  const char *t = e == BR_ERR_X509_EXPIRED ? "the certificate is not valid at the time of the unit's clock" : e == BR_ERR_X509_NOT_TRUSTED ? "the certificate is from an authority this app does not know"
    : e == BR_ERR_X509_BAD_SERVER_NAME ? "the certificate is for another host" : e == 0 || e == BR_ERR_IO ? (pl_ticks() - c->heard >= c->patience ? "no answer" : "the connection was lost") : "the secure connection failed";
  st_fmt(c->err, sizeof c->err, "%s: %s (TLS %d)", when, halted(c) ? "stopped" : t, e);
  hc_close(c);
  return -1;
}

/* One attempt: registers the address with the port it has, or as if it had the usual one, and connects. 0 ok, else *code: the system's error */
static int reach(hc *c, int as_443, u32 *no, int *fresh, int *code, char *why, u32 whycap)
{
  char url[240], ip[32], permit[160] = "";
  int refused;
  *code = 0;
  st_fmt(url, sizeof url, "%s://%s:%u/", c->plain ? "http" : "https", c->host, as_443 ? 443u : (u32)c->port);
  refused = permit_acquire(url, no, fresh, c->stopped, c->ctx, permit, sizeof permit);     /* refused: try all the same, the firewall rules may do */
  if (refused == PERMIT_STOPPED) { st_copy(why, whycap, "stopped"); return -1; }
  c->sock = pl_connect(direct(c->host, ip, sizeof ip) ? ip : c->host, c->port, c->connect_ms, c->stopped, c->ctx, code, why, whycap);
  c->counted = c->sock >= 0;
  permit_done(c->counted);
  if (c->sock >= 0) return 0;
  if (refused) { st_cat(why, whycap, "; network permit: "); st_cat(why, whycap, permit); }
  return -1;
}

#define BLOCKED 10013                                 /* the unit's firewall says no */
#define SILENT(e) ((e) == -2 || (e) == 10060)

/* What works in the car for sure is a registration made just now, for port 443. So one from before that seems to be lost is made anew,
 * and a server at another port that is blocked is registered at the usual port as well: the rule in the firewall names the real one. */
static int find_way(hc *c, char *why, u32 whycap)
{
  u32 no = 0;
  int fresh, code, as = c->port != 443 && !c->plain && g_as_443;
  if (!reach(c, as, &no, &fresh, &code, why, whycap)) return 0;
  if (!fresh && (code == BLOCKED || SILENT(code)) && !halted(c)) {
    pl_log("network: %s with the registration from before, it is made anew", code == BLOCKED ? "blocked" : "no answer");
    if (!reach(c, as, &no, &fresh, &code, why, whycap)) return 0;
  }
  if (code == BLOCKED && c->port != 443 && !c->plain && !halted(c)) {
    pl_log("network: blocked, registered at %s; now %s", as ? "port 443" : "the server's own port", as ? "at its own" : "at port 443");
    no = 0;
    if (!reach(c, !as, &no, &fresh, &code, why, whycap)) { g_as_443 = !as; pl_log("network: that way it works"); return 0; }
  }
  return -1;
}

static int open_it(hc *c)
{
  u8 seed[32];
  char why[320] = "";
  u32 days, secs, t0 = pl_ticks();
  c->no_way = 1;
  pl_allow_port(c->port);
  if (find_way(c, why, sizeof why)) { st_copy(c->err, sizeof c->err, why); return -1; }
  c->heard = pl_ticks();
  if (c->plain) { c->no_way = 0; return 0; }
  if (!g_ntas) { hc_close(c); st_copy(c->err, sizeof c->err, "no trusted certificate roots are loaded (cacert.pem)"); return -1; }
  c->sc = pl_alloc(sizeof *c->sc); c->xc = pl_alloc(sizeof *c->xc); c->iobuf = pl_alloc(BR_SSL_BUFSIZE_BIDI);
  if (!c->sc || !c->xc || !c->iobuf) { hc_close(c); st_copy(c->err, sizeof c->err, "out of memory"); return -1; }
  br_ssl_client_init_full(c->sc, c->xc, g_tas, g_ntas);
  br_ssl_engine_set_versions(&c->sc->eng, BR_TLS12, BR_TLS12);
  pl_now(&days, &secs);
  br_x509_minimal_set_time(c->xc, days, secs);
  br_ssl_engine_set_buffer(&c->sc->eng, c->iobuf, BR_SSL_BUFSIZE_BIDI, 1);
  pl_random(seed, sizeof seed);
  br_ssl_engine_inject_entropy(&c->sc->eng, seed, sizeof seed);
  if (!br_ssl_client_reset(c->sc, c->host, 0)) return broken(c, "TLS could not start");
  br_sslio_init(&c->io, &c->sc->eng, low_read, c, low_write, c);
  if (br_sslio_flush(&c->io) < 0 || !(br_ssl_engine_current_state(&c->sc->eng) & BR_SSL_SENDAPP)) return broken(c, "handshake");
  c->no_way = 0;
  pl_log("secure connection made in %u ms", pl_ticks() - t0);
  return 0;
}

static int rd_byte(hc *c)
{
  if (c->pos >= c->len) {
    int n = c->sc ? br_sslio_read(&c->io, c->in, sizeof c->in) : low_read(c, c->in, sizeof c->in);
    if (n <= 0) return -1;
    c->pos = 0; c->len = (u32)n;
  }
  return c->in[c->pos++];
}

/* a line of the head, without its end; of one that is too long the start is kept */
static int rd_line(hc *c, char *out, u32 cap)
{
  u32 n = 0;
  for (;;) {
    int ch = rd_byte(c);
    if (ch < 0 || n > 65536u) return -1;
    if (ch == '\n') break;
    if (ch == '\r') continue;
    if (n + 1 < cap) out[n] = (char)ch;
    n++;
  }
  out[n < cap ? n : cap - 1] = 0;
  return (int)n;
}

static int send_it(hc *c, const char *method, const char *path, const char *more)
{
  st_buf b;
  int bad;
  sb_init(&b);
  sb_str(&b, method); sb_str(&b, " "); sb_str(&b, path); sb_str(&b, " HTTP/1.1\r\nHost: "); sb_str(&b, c->host);
  if (c->port != (c->plain ? 80 : 443)) sb_fmt(&b, ":%u", (u32)c->port);
  sb_str(&b, "\r\nUser-Agent: SensusPlex/" ST_VERSION "\r\nAccept: application/json\r\n");
  if (more) sb_str(&b, more);
  if (!st_eq(method, "GET")) sb_str(&b, "Content-Length: 0\r\n");
  sb_str(&b, "\r\n");
  bad = b.failed || (c->sc ? br_sslio_write_all(&c->io, b.p, b.len) < 0 || br_sslio_flush(&c->io) < 0 : pl_send(c->sock, b.p, b.len));
  if (b.p) memset(b.p, 0, b.len);
  sb_free(&b);
  return bad;
}

static int head(hc *c, char *line, u32 cap)
{
  int n, have = 0;
  n = rd_line(c, line, cap);
  if (n < 12 || !st_starts(line, "HTTP/1.")) return -1;
  c->closing = line[7] == '0'; c->chunked = 0; c->left = 0; c->over = 0; c->first = 1;
  c->status = (u32)(line[9] - '0') * 100u + (u32)(line[10] - '0') * 10u + (u32)(line[11] - '0');
  for (;;) {
    char *v = line;
    n = rd_line(c, line, cap);
    if (n < 0) return -1;
    if (!n) break;
    while (*v && *v != ':') v++;
    if (!*v) continue;
    *v++ = 0;
    while (*v == ' ') v++;
    if (st_ieq(line, "Content-Length")) have = st_parse_u32(v, &c->left);
    else if (st_ieq(line, "Transfer-Encoding")) c->chunked = st_find(v, "chunked") != 0;
    else if (st_ieq(line, "Connection")) { if (st_ieq(v, "close")) c->closing = 1; }
  }
  c->until_close = !c->chunked && !have && c->status != 204;
  c->length = have ? c->left : 0;
  return 0;
}

int hc_request(hc *c, const char *method, const char *path, const char *more)
{
  char *line = pl_alloc(1024);
  int again, rc = -1;
  if (!line) { st_copy(c->err, sizeof c->err, "out of memory"); return -1; }
  do {                                                 /* a connection kept from before may have ended meanwhile: then once more over a new one */
    again = c->sock >= 0 && c->used;
    c->status = 0;
    if (c->sock < 0 && open_it(c)) break;
    c->heard = pl_ticks();
    if (!send_it(c, method, path, more) && !head(c, line, 1024)) { rc = 0; c->used++; break; }
    broken(c, "waiting for the answer");
  } while (again && !halted(c));
  pl_free(line);
  return rc;
}

/* bytes of the connection as they are, up to n; what has been read ahead first */
static int rd_some(hc *c, u8 *to, u32 n)
{
  int r;
  if (c->pos < c->len) {
    if (n > c->len - c->pos) n = c->len - c->pos;
    memcpy(to, c->in + c->pos, n);
    c->pos += n;
    return (int)n;
  }
  r = c->sc ? br_sslio_read(&c->io, to, n) : low_read(c, to, n);
  return r > 0 ? r : -1;
}

int hc_read(hc *c, void *to, u32 n)
{
  int r;
  if (c->over || !n) return 0;
  if (c->sock < 0) return -1;
  if (halted(c)) return broken(c, "reading");
  if (c->until_close) { r = rd_some(c, to, n); if (r < 0) { c->over = 1; hc_close(c); return 0; } return r; }
  if (!c->left) {
    char t[32];
    u32 i, size = 0;
    if (!c->chunked) goto end;
    if (!c->first && rd_line(c, t, sizeof t) != 0) return broken(c, "reading");
    c->first = 0;
    if (rd_line(c, t, sizeof t) < 1 || st_hexval(t[0]) < 0) return broken(c, "reading");
    for (i = 0; i < 7 && st_hexval(t[i]) >= 0; i++) size = size * 16u + (u32)st_hexval(t[i]);
    if (!size) { rd_line(c, t, sizeof t); goto end; }
    c->left = size;
  }
  r = rd_some(c, to, n < c->left ? n : c->left);
  if (r < 0) return broken(c, "reading");
  c->left -= (u32)r;
  return r;
end:
  c->over = 1;
  if (c->closing) hc_close(c);
  return 0;
}

int hc_body(hc *c, st_buf *b, u32 most)
{
  u8 t[1024];
  int n;
  while ((n = hc_read(c, t, sizeof t)) > 0) {
    if (b->len + (u32)n > most) { hc_close(c); st_copy(c->err, sizeof c->err, "the answer is too long"); return -1; }
    sb_add(b, t, (u32)n);
  }
  if (n < 0) return -1;
  sb_add(b, "", 1);
  if (b->failed) { hc_close(c); st_copy(c->err, sizeof c->err, "out of memory"); return -1; }
  b->len--;
  return 0;
}
