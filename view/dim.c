/* dim.c - what plays, on the driver display: four lines and the path of a picture for QVICIFBuiltInDIM of QtVictoriaIF.dll. The car shows them
 * while this app has the sound; its DIMManager.exe reads the picture itself (8 to 153599 bytes). An 8-inch display leaves the picture out.
 * (After Android Auto+, where this runs in a car.) */
#include "unit.h"

typedef struct { const char *p; u32 n; } text;
/* the 0 at the end counts: the car copies just so many bytes and then reads on to a 0 */
static text text_of(const char *s) { text t = { s, 0 }; while (s[t.n]) t.n++; if (t.n) t.n++; return t; }
static int (*tell)(const void *, const text *, const text *, const text *, const text *, const text *);

static void *reach(void)
{
  void *(*instance)(void) = qvi("?GetInstance@QVICIFBuiltInDIM@@SAPAV1@XZ");
  void (*begin)(void *) = qvi("?Initialize@QVICIFBuiltInDIM@@QAAXXZ");
  tell = qvi("?RequestSetNowPlayingInfo@QVICIFBuiltInDIM@@QBA_NUQVICIF_Common_String@@0000@Z");
  void *dim = instance && begin && tell ? instance() : 0;
  LOG("[dim] %s", dim ? "the first time: the driver display is opened" : "the driver display cannot be reached on this unit");
  if (dim) begin(dim);
  return dim;
}

static void show(void *unused)
{
  static player_now now, want;
  void *dim = 0;
  int left = 0, was_ours = 0;
  u32 at = 0, wait = 0;
  (void)unused;
  touch_stack(8);
  for (;; Sleep(300)) {
    int ours = sound_ours;
    if (ours && !was_ours && want.kind) left = 2;      /* the car may have shown another's meanwhile */
    was_ours = ours;
    if (!ours) continue;                               /* it shows the other source */
    player_showing(&now);
    if (!g_set.display) memset(&now, 0, sizeof now);
    if (memcmp(&now, &want, sizeof now)) {
      want = now; left = 2;                            /* The car drops an update while it is busy with the last one, and says nothing: so each goes twice */
      if (wait > 700) wait = 700;
    }
    if (!left || GetTickCount() - at < wait) continue;
    if (!dim && !(dim = reach())) return;
    text t[5] = { text_of(want.kind ? "TV" : ""), text_of(want.group), text_of(""), text_of(want.title), text_of("") };
    int ok = tell(dim, &t[0], &t[1], &t[2], &t[3], &t[4]) & 0xFF;
    if (ok) left--; else LOG("[dim] not taken");
    at = GetTickCount(); wait = !ok ? 5000 : left ? 3000 : 700;
  }
}
void dim_start(void) { pl_thread_at(show, 0, 252); }
