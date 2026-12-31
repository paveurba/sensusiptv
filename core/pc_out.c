/* pc_out.c - what takes the sound and the pictures where there is no unit to do it: on a PC, for tests and preview, and when the unit's program
 * is run in the emulator. It listens at the right speed (or a multiple of it) and can keep what it got. */
#include "app.h"
#include "platform/platform.h"
#include "media/flow.h"

static pl_file wav, h264, times;
static int fast = 1;

static void listen_(void *unused)
{
  static short b[480 * 2];
  u32 t = pl_ticks(), k = 0;
  (void)unused;
  for (;;) {
    if (player_wants_sound()) {
      int n = pcm_take(b, 480);
      if (n && wav) pl_write(wav, b, (u32)n * 4);
    }
    k += 10;
    while (pl_ticks() - t < k / (u32)fast) pl_sleep(1);
    if (k > 1000000) { k = 0; t = pl_ticks(); }
  }
}
static void look(void *unused)
{
  static vpic v;
  (void)unused;
  for (;;) {
    pcm_now w;
    char line[60];
    if (!vq_take(&v)) { pl_sleep(5); continue; }
    for (;;) { pcm_where(&w); if (w.epoch != v.epoch || (w.begun && (int)(w.ms - v.pts) >= -200)) break; pl_sleep(5); }
    if (w.epoch != v.epoch) continue;
    if (h264) pl_write(h264, v.p, v.n);
    if (times) { int n = st_fmt(line, sizeof line, "%u %u %u %u\n", v.epoch, v.pts, w.ms, v.n); pl_write(times, line, (u32)n); }
  }
}

#ifndef ST_IHU
/* ---- for tools/preview.py: the sound through the PC's own output, the pictures and the clock to the window of the preview ---- */
#include "media/own.h"
#define BUFFERS 10
static int to = -1;

#ifdef _WIN32
#include "platform/win.h"
#include <mmsystem.h>
static void play_(void *unused)
{
  static short b[BUFFERS][480 * 2];
  static WAVEHDR h[BUFFERS];
  WAVEFORMATEX f = { WAVE_FORMAT_PCM, 2, 48000, 48000 * 4, 4, 16, 0 };
  HWAVEOUT out = 0;
  int i;
  if (waveOutOpen(&out, WAVE_MAPPER, &f, 0, 0, CALLBACK_NULL)) { pl_log("preview: this PC has no sound output, it plays in silence"); listen_(unused); return; }
  for (i = 0; i < BUFFERS; i++) { h[i].lpData = (char *)b[i]; h[i].dwBufferLength = sizeof b[i]; waveOutPrepareHeader(out, &h[i], sizeof h[i]); h[i].dwFlags |= WHDR_DONE; }
  pcm_late((BUFFERS - 1) * 10);
  for (i = 0; ; i = (i + 1) % BUFFERS) {
    int n;
    while (!(*(volatile DWORD *)&h[i].dwFlags & WHDR_DONE)) pl_sleep(2);
    n = player_wants_sound() ? pcm_take(b[i], 480) : 0;
    if (n < 480) memset(b[i] + n * 2, 0, (size_t)(480 - n) * 4);
    waveOutWrite(out, &h[i], sizeof h[i]);
  }
}
#elif defined(__APPLE__)
#include <AudioToolbox/AudioToolbox.h>
static void more(void *unused, AudioQueueRef a, AudioQueueBufferRef b)
{
  short *p = b->mAudioData;
  int n = player_wants_sound() ? pcm_take(p, 480) : 0;
  (void)unused;
  if (n < 480) memset(p + n * 2, 0, (size_t)(480 - n) * 4);
  b->mAudioDataByteSize = 480 * 4;
  AudioQueueEnqueueBuffer(a, b, 0, 0);
}
static void play_(void *unused)
{
  AudioStreamBasicDescription f = { 48000, kAudioFormatLinearPCM, kLinearPCMFormatFlagIsSignedInteger | kLinearPCMFormatFlagIsPacked, 4, 1, 4, 2, 16, 0 };
  AudioQueueRef a;
  int i;
  if (AudioQueueNewOutput(&f, more, 0, 0, 0, 0, &a)) { pl_log("preview: no sound output, it plays in silence"); listen_(unused); return; }
  pcm_late((BUFFERS - 1) * 10);
  for (i = 0; i < BUFFERS; i++) { AudioQueueBufferRef b; if (!AudioQueueAllocateBuffer(a, 480 * 4, &b)) more(0, a, b); }
  AudioQueueStart(a, 0);
}
#else
static void play_(void *unused) { listen_(unused); }
#endif

static void colours(u8 *to, const own_picture *o)      /* blue, green, red, 255 */
{
  int x, y;
#define CUT(a) (u8)((a) < 0 ? 0 : (a) > 0xFFFF ? 255 : (a) >> 8)
  for (y = 0; y < o->h; y++) {
    const u8 *l = o->y + y * o->y_row, *u = o->u + (y >> 1) * o->uv_row, *v = o->v + (y >> 1) * o->uv_row;
    for (x = 0; x < o->w; x++, to += 4) {
      int c = 298 * (l[x] - 16) + 128, d = u[x >> 1] - 128, e = v[x >> 1] - 128, b = c + 516 * d, g = c - 100 * d - 208 * e, r = c + 409 * e;
      to[0] = CUT(b); to[1] = CUT(g); to[2] = CUT(r); to[3] = 255;
    }
  }
}

/* what goes to the window: { kind, epoch, ms, w, h, bytes } and the bytes. Kind 1: the clock; 2: a picture, decoded, in the order of the coded ones */
static int tell(u32 kind, u32 epoch, u32 ms, int w, int h, const u8 *p, u32 n)
{
  u32 a[6] = { kind, epoch, ms, (u32)w, (u32)h, n };
  return pl_send(to, a, sizeof a) || (n && pl_send(to, p, n));
}
static void hand_over(void *unused)
{
  static vpic v;
  static u8 *rgb;
  static u32 room;
  own_picture o;
  int have = 0, gate = 1, r;
  u32 epoch = 0, before = 0;
  (void)unused;
  if (!own_open()) { pl_log("preview: no decoder"); return; }
  for (;;) {
    pcm_now w;
    pcm_where(&w);
    if (w.begun && tell(1, w.epoch, w.ms, 0, 0, 0, 0)) break;
    if (w.epoch != epoch) { epoch = w.epoch; before = 0; gate = 1; }
    while (have || (have = vq_take(&v)) != 0) {
      if (v.epoch == w.epoch) {
        if (w.begun ? (int)(v.pts - w.ms) > 1000 : before >= 40) break;      /* early enough */
        have = 0; before++;
        if (gate && !own_whole(v.p, v.n)) continue;
        gate = 0;
        r = own_decode(v.p, v.n, &o);
        if (r < 0) { gate = 1; pl_log("preview: a picture that cannot be decoded"); }
        if (r <= 0) continue;
        if ((u32)(o.w * o.h * 4) > room) { pl_free(rgb); room = (u32)(o.w * o.h * 4); rgb = pl_alloc(room); }
        colours(rgb, &o);
        if (tell(2, v.epoch, v.pts, o.w, o.h, rgb, (u32)(o.w * o.h * 4))) goto gone;
      }
      have = 0;
    }
    pl_sleep(10);
  }
gone:
  pl_log("preview: the window is gone");
}

int out_show(u16 port, int silent)
{
  char why[160];
  int code;
  to = pl_connect("127.0.0.1", port, 3000, 0, 0, &code, why, sizeof why);
  if (to < 0) { pl_log("preview: %s", why); return -1; }
  player_pictures(PIC_OK); player_parked(1); player_sound(1);
  pl_thread(silent ? listen_ : play_, 0);
  pl_thread(hand_over, 0);
  return 0;
}
#endif

void out_start(const char *dump, int speed)
{
  char p[340];
  fast = speed > 0 ? speed : 1;
  if (dump) {
    st_fmt(p, sizeof p, "%s\\sound.raw", dump); wav = pl_open(p, 1);
    st_fmt(p, sizeof p, "%s\\pictures.h264", dump); h264 = pl_open(p, 1);
    st_fmt(p, sizeof p, "%s\\pictures.txt", dump); times = pl_open(p, 1);
  }
  player_pictures(PIC_OK); player_parked(1); player_sound(1);
  pl_thread(listen_, 0);
  pl_thread(look, 0);
}
