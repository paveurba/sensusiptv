/* permit.h - how the core asks the window's thread for the network.
 *
 * The unit opens its way to the internet for an app only when the app registers the address with the unit's network framework
 * (QVICIFStreamCore in QtVictoriaIF.dll), and those calls have to come from the thread that made the application object. So a thread
 * of the core writes the address it wants into this block, and a timer of the window answers there (view/permit_view.h, permit.cpp).
 * One address at a time. */
#pragma once

#define PERMIT_WAITING 0u
#define PERMIT_READY 1u
#define PERMIT_FAILED 2u

typedef struct {
  unsigned beat;                            /* window: GetTickCount() at its last look, never 0; 0: no window */
  unsigned want;                            /* core: counts up with each request, written last */
  char host[256];                           /* core: the address wanted, "https://name:port/", "" = give the registration back */
  unsigned done;                            /* window: the request that state and text answer, written last */
  unsigned state;                           /* window: PERMIT_READY or PERMIT_FAILED */
  unsigned epoch;                           /* window: changes when a new one starts */
  char text[160];                           /* window: what happened, for the log and the screen */
} permit_block;

#ifdef __cplusplus
extern "C"
#else
extern
#endif
permit_block g_permit;

#define PERMIT_LOAD(p) __atomic_load_n(&(p), __ATOMIC_ACQUIRE)
#define PERMIT_STORE(p, v) __atomic_store_n(&(p), (v), __ATOMIC_RELEASE)
