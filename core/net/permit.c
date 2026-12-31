/* permit.c - the core's side of the network permit (permit.h says why there is one). What is asked for is an address of somebody's
 * own server, so the log does not name it.
 *
 * As in Homebrew and Weather, which get online in the car: wait for the window, register, connect, and give the registration back when
 * nothing is connected any more. One kept for ever is lost without a word (Weather 0.1.0). They do one job at a time; here several
 * threads connect, so the registration does not change while another thread is still connecting with it. */
#include "util/util.h"
#include "platform/platform.h"
#include "net/net.h"
#include "net/permit.h"

#define WINDOW_MS 30000u                    /* the window may still be starting */
#define ANSWER_MS 25000u                    /* how long it may take to answer */
#define IDLE_MS 10000u                      /* nothing connected for so long: given back */

permit_block g_permit;
static int g_on;
static volatile int g_busy;                 /* whoever has it may change what follows */
static char g_held[256];
static u32 g_no;                            /* counts the registrations */
static int g_connecting, g_open;            /* threads between permit_acquire and permit_done; connections that are open */
static u32 g_last;                          /* when it was needed last */

void permit_enable(int on) { g_on = on; }

static int take(int (*stopped)(void *), void *ctx)
{
  while (__atomic_exchange_n(&g_busy, 1, __ATOMIC_ACQUIRE)) { if (stopped && stopped(ctx)) return -1; pl_sleep(20); }
  return 0;
}
static void give(void) { __atomic_store_n(&g_busy, 0, __ATOMIC_RELEASE); }

static int ask(const char *url, int (*stopped)(void *), void *ctx, char *why, u32 whycap)
{
  u32 t, seq;
  g_held[0] = 0;
  if (st_len(url) >= sizeof g_held) { st_copy(why, whycap, "the address is too long"); return -1; }
  for (t = pl_ticks(); !PERMIT_LOAD(g_permit.beat); pl_sleep(50)) {
    if (stopped && stopped(ctx)) { st_copy(why, whycap, "stopped"); return -1; }
    if (pl_ticks() - t > WINDOW_MS) { st_copy(why, whycap, "the app's window is not there"); pl_log("permit: %s", why); return -1; }
  }
  seq = g_permit.want + 1;
  st_copy(g_permit.host, sizeof g_permit.host, url);
  PERMIT_STORE(g_permit.want, seq);
  for (t = pl_ticks(); PERMIT_LOAD(g_permit.done) != seq; pl_sleep(20)) {
    if (stopped && stopped(ctx)) { st_copy(why, whycap, "stopped"); return -1; }      /* the next request takes the place of this one */
    if (pl_ticks() - t > ANSWER_MS) { st_copy(why, whycap, "the app's window did not answer the network request"); pl_log("permit: %s", why); return -1; }
  }
  if (g_permit.state != PERMIT_READY) {
    st_copy(why, whycap, g_permit.text);
    pl_log("permit: refused: %s", why);
    return -1;
  }
  st_copy(g_held, sizeof g_held, url);
  g_no++;
  pl_log("permit: %s after %u ms", g_permit.text, pl_ticks() - t);
  return 0;
}

int permit_acquire(const char *url, u32 *no, int *fresh, int (*stopped)(void *), void *ctx, char *why, u32 whycap)
{
  int r = 0;
  *fresh = 1;
  if (!g_on || st_starts(url, "http://127.0.0.1")) return 0;
  for (;;) {
    if (take(stopped, ctx)) { st_copy(why, whycap, "stopped"); return PERMIT_STOPPED; }
    if (st_ieq(g_held, url) && g_no != *no) { *fresh = 0; break; }      /* still registered, and not the one that was found to be lost */
    if (!g_connecting) { r = ask(url, stopped, ctx, why, whycap); break; }
    give();
    if (stopped && stopped(ctx)) { st_copy(why, whycap, "stopped"); return PERMIT_STOPPED; }
    pl_sleep(20);
  }
  *no = g_no;
  g_connecting++; g_last = pl_ticks();
  give();
  return r;
}

void permit_done(int connected)
{
  if (!g_on) return;
  take(0, 0);
  if (g_connecting > 0) g_connecting--;
  if (connected) g_open++;
  g_last = pl_ticks();
  give();
}

void permit_closed(void)
{
  if (!g_on) return;
  take(0, 0);
  if (g_open > 0) g_open--;
  g_last = pl_ticks();
  give();
}

void permit_idle(void)
{
  char why[160];
  if (!g_on || __atomic_exchange_n(&g_busy, 1, __ATOMIC_ACQUIRE)) return;
  if (g_held[0] && !g_connecting && !g_open && pl_ticks() - g_last > IDLE_MS) {
    ask("", 0, 0, why, sizeof why);
    g_held[0] = 0;
  }
  give();
}
