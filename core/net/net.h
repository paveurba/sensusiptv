/* net.h - getting online: the network permit, and HTTP(S) connections that stay open */
#pragma once
#include "util/util.h"
#include "bearssl.h"

/* ---- the network permit, asked of the window (permit.c) ---- */
void permit_enable(int on);
#define PERMIT_STOPPED -2
/* Registers "https://name:port/" and holds it there until permit_done. *no: 0, or the number of a registration that turned out to be lost;
 * afterwards the number of this one. *fresh: 0 when it was there from before. 0: connect now; -1: refused, try all the same;
 * PERMIT_STOPPED: given up, and permit_done must not be called. */
int permit_acquire(const char *url, u32 *no, int *fresh, int (*stopped)(void *), void *ctx, char *why, u32 whycap);
void permit_done(int connected);
void permit_closed(void);                             /* one of the connections is closed */
void permit_idle(void);                               /* now and then: gives the registration back when nothing is connected */

/* ---- connections (client.c). Each belongs to one thread. ---- */
int http_load_roots(const char *pem_path);            /* number of trusted roots, <=0 on failure */
void hc_plain(int on);                                /* 1: http:// is allowed as well: most channels have no other address */

typedef struct {
  int sock;
  char host[200]; u16 port; int plain;                /* where to: hc_to */
  br_ssl_client_context *sc;
  br_x509_minimal_context *xc;
  br_sslio_context io;
  u8 *iobuf;
  u8 in[4096];
  u32 pos, len;
  int chunked, first, until_close, closing;           /* the answer that is being read */
  u32 left;
  int over;                                           /* 1: read to its end */
  u32 used;                                           /* requests over this connection so far */
  u32 patience, heard;                                /* ms of silence that are allowed; when something last came */
  u32 connect_ms;                                     /* how long connecting may take */
  int (*stopped)(void *); void *ctx;                  /* gives up soon once this says so; 0: never */
  u32 status, length;                                 /* of the answer; length 0: not told */
  int no_way;                                         /* 1: the last failure was that no connection could be made at all */
  char location[1024];                               /* where the answer points to, or "" */
  char err[160];
  int counted;                                        /* permit_closed is still to be called */
} hc;

void hc_init(hc *c, u32 patience, int (*stopped)(void *), void *ctx);
int hc_to(hc *c, const char *base);                   /* "https://name[:port]": the server from now on; closes a connection to another one. 0 ok */
void hc_close(hc *c);
/* Sends a request and reads the answer's head. head: more lines of the request, each with its \r\n, or 0.
 * 0: c->status holds the server's answer; -1: c->err */
int hc_request(hc *c, const char *method, const char *path, const char *head);
int hc_read(hc *c, void *to, u32 n);                  /* some of the answer: how many bytes, 0 at its end, -1 it broke off */
#define HC_URL 2048
int url_join(const char *base, const char *ref, char *out, u32 cap);      /* out may be base. 0 ok */
/* GET of a whole address, followed wherever it leads; at: where it was in the end (cap: at most HC_URL). 0: c->status holds the answer; -1: c->err */
int hc_get(hc *c, const char *url, char *at, u32 cap);
int hc_body(hc *c, st_buf *b, u32 most);              /* all of it, with a 0 after it; the connection is kept if the server keeps it. 0 ok */
