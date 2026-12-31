/* video.c - the pictures of films: decoded, and the choice of the picture that belongs to the sound that is heard now. There are two decoders.
 *
 * The app's own (core/media/own.c, FFmpeg's) runs on the processor, on every unit, and is the one that is used unless the settings say otherwise:
 *
 *   flow.c -> [decoder thread]: decode, copy -> pictures with their times -> the drawing thread takes the one that is due
 *
 * The unit's own H.264 decoder (Renesas OpenMAX IL, libomxr_core.dll), used the way the unit's DecoderFilterH264.dll uses it, is for when that
 * one cannot keep up:
 *
 *   flow.c -> [decoder thread] -> OMX -> [picture thread]: copy -> six pictures with their times -> the drawing thread takes the one that is due
 *
 * An IHU 3.0 has no such library. This part is Android Auto+'s, where it runs in a car, with streams whose
 * pictures come in the order in which they are shown. Here they do not (B-pictures): the decoder is expected to put them in order, and to hand
 * the time of each through. If it does not hand it through, the earliest time that is still due is taken.
 *
 * The parameter numbers and structures were read out of the unit's DLLs. Structures are arrays of 32-bit words here. */
#include "unit.h"
#include "media/flow.h"
#include "media/own.h"
#include "media/halve.h"

enum { STATE_LOADED = 1, STATE_IDLE = 2, STATE_RUN = 3, CMD_STATE = 0 };
enum { P_VIDEO_INIT = 0x01000004, P_PORT = 0x02000001, P_FORMAT = 0x06000001, P_STORE_UNIT = 0x7F005000 };
enum { FLAG_EOS = 1, FLAG_END_OF_FRAME = 0x10, NV12 = 0x15, TRY_LATER = (int)0x80001011 };

typedef struct {                                       /* OMX_BUFFERHEADERTYPE */
  u32 size, version; u8 *data; u32 room, filled, offset; void *app, *platform, *in_private, *out_private, *mark, *mark_data;
  u32 ticks, pad, time_lo, time_hi, flags, out_port, in_port;
} omx_buffer;
typedef char buffer_check[__builtin_offsetof(omx_buffer, flags) == 0x40 && __builtin_offsetof(omx_buffer, ticks) == 0x30 ? 1 : -1];
typedef struct omx {                                   /* OMX_COMPONENTTYPE */
  u32 size, version; void *component, *app; void *get_version;
  int (*command)(struct omx *, u32, u32, void *);
  int (*get)(struct omx *, u32, void *); int (*set)(struct omx *, u32, void *);
  void *get_config, *set_config, *extension; int (*state)(struct omx *, u32 *); void *tunnel, *use;
  int (*allocate)(struct omx *, omx_buffer **, u32, void *, u32); int (*release)(struct omx *, u32, omx_buffer *);
  int (*empty)(struct omx *, omx_buffer *); int (*fill)(struct omx *, omx_buffer *);
} omx;
typedef char omx_check[__builtin_offsetof(omx, command) == 0x14 && __builtin_offsetof(omx, allocate) == 0x38 && __builtin_offsetof(omx, empty) == 0x40 ? 1 : -1];

static struct { int w, h; } now;                       /* what the open decoder was opened for */
static lock lk;
static HANDLE room, state_event, filled_event;

/* ---- the pictures that wait to be shown ---- */
#define KEEP 10
static struct { u8 *y; u32 epoch, pts; int state; } pic[KEEP];      /* state: 0 free, 1 being filled, 2 waits, 3 on the screen */
static u32 pic_room;
static int pic_w, pic_h;
static volatile int picture_mode, taking;              /* taking: the picture thread has a buffer of the decoder in its hands */
static volatile u32 pictures, shown_n, late_n;

/* the times of the pictures that are inside the decoder */
#define TIMES 64
static struct { u32 lo, epoch, pts; } times[TIMES];
static int times_n;

/* ---- the decoder ---- */
static struct {
  HANDLE dll; int (*init)(void), (*deinit)(void), (*get)(omx **, const char *, void *, void *), (*release)(omx *), (*log_mode)(u32);
} lib;
static omx *dec;
static int omx_inited;
static volatile u32 at_state;
static volatile int kept_back;                         /* output buffers it would not take back */
static volatile int broken;                            /* errors since the last picture */
#define PORT_WORDS 24
static u32 port[2][PORT_WORDS];
static u32 first_port;
#define MOST 32
static omx_buffer *in_all[MOST], *out_all[MOST];
static omx_buffer *in_free[MOST], *out_full[64];
static volatile u32 in_put, in_got, out_put, out_got;
static u32 fed, ready_told;

static int on_omx_event(omx *h, void *app, u32 event, u32 a, u32 b, void *p)
{
  (void)h; (void)app; (void)p;
  if (event == 0) { LOG("[video] done: command %u, %u", a, b); if (a == CMD_STATE) { at_state = b; SetEvent(state_event); } }
  else if (event == 1) { LOG("[video] the decoder reports error %x (%u)", a, b); if (a != 0x80001005u) broken++; }
  else if (event == 3) LOG("[video] the decoder has new settings for port %u (%x)", a, b);
  else LOG("[video] decoder event %u: %x %x", event, a, b);
  return 0;
}
static int on_emptied(omx *h, void *app, omx_buffer *b) { (void)h; (void)app; lock_in(&lk); in_free[in_put++ % MOST] = b; lock_out(&lk); SetEvent(room); return 0; }
static int on_filled(omx *h, void *app, omx_buffer *b) { (void)h; (void)app; lock_in(&lk); out_full[out_put++ % 64] = b; lock_out(&lk); SetEvent(filled_event); return 0; }
static void *const callbacks[3] = { (void *)on_omx_event, (void *)on_emptied, (void *)on_filled };

static int go_to(u32 state, const char *name)
{
  ResetEvent(state_event);
  int e = dec->command(dec, CMD_STATE, state, 0);
  LOG("[video] to state %s: %x", name, e);
  return e;
}
static int reached(u32 state, const char *name)
{
  for (u32 t = GetTickCount(); GetTickCount() - t < 2000; ) { if (at_state == state) return 1; WaitForSingleObject(state_event, 50); }
  LOG("[video] the decoder does not reach the state %s", name);
  return 0;
}

static void show_port(const char *when, const u32 *p)
{
  LOG("[video] port %u, %s: %u buffers (at least %u) of %u bytes, %ux%u, row %d, rows %u, coding %x, colour %x", p[2], when, p[4], p[5], p[6], p[12], p[13], (int)p[14], p[15], p[19], p[20]);
}

static void shut(void)
{
  if (!dec && !omx_inited) return;
  if (!dec) { if (lib.deinit) lib.deinit(); omx_inited = 0; return; }
  LOG("[video] closing the decoder, %u pictures were given to it, %u came out, %u were on the screen, %u were too late", fed, pictures, shown_n, late_n);
  lock_in(&lk); picture_mode = 0; lock_out(&lk);
  for (u32 t = GetTickCount(); taking; Sleep(1)) if (GetTickCount() - t > 1000) { LOG("[video] the picture thread does not let go of a buffer"); break; }
  __sync_synchronize();
  if (at_state == STATE_RUN && !go_to(STATE_IDLE, "idle")) reached(STATE_IDLE, "idle");
  if (at_state == STATE_IDLE) go_to(STATE_LOADED, "loaded");
  for (int i = 0; i < MOST; i++) {
    if (in_all[i]) dec->release(dec, first_port, in_all[i]);
    if (out_all[i]) dec->release(dec, first_port + 1, out_all[i]);
    in_all[i] = out_all[i] = 0;
  }
  reached(STATE_LOADED, "loaded");
  lock_in(&lk);
  omx *d = dec; dec = 0;
  in_put = in_got = out_put = out_got = 0; times_n = 0;
  lock_out(&lk);
  lib.release(d);
  if (omx_inited && lib.deinit) lib.deinit();
  omx_inited = 0;
}

static int look_for_it(void)                           /* 1: the library is there and has what is needed */
{
  HANDLE d = dll_load("libomxr_core.dll");
  if (!d) return 0;
  lib.init = dll_function(d, "OMX_Init"); lib.deinit = dll_function(d, "OMX_Deinit");
  lib.get = dll_function(d, "OMX_GetHandle"); lib.release = dll_function(d, "OMX_FreeHandle"); lib.log_mode = dll_function(d, "OMXR_SetLogMode");
  return lib.init && lib.get && lib.release;
}

#define TRY(what, call) do { int e_ = (call); if (e_) { LOG("[video] " what " failed: %x", e_); return 0; } } while (0)

static int open_decoder(int w, int h)                  /* 1: it runs */
{
  u32 init[4] = { 16, 0 }, unit[4] = { 16, 0 };
  if (lib.log_mode) lib.log_mode(0);
  broken = kept_back = 0; at_state = STATE_LOADED;
  lock_in(&lk); in_put = in_got = out_put = out_got = 0; lock_out(&lk);
  fed = ready_told = 0; times_n = 0;
  TRY("OMX_Init", lib.init());
  omx_inited = 1;
  omx *comp = 0;
  TRY("OMX_GetHandle", lib.get(&comp, "OMX.RENESAS.VIDEO.DECODER.H264", 0, (void *)callbacks));
  if (!comp) return 0;
  lock_in(&lk); dec = comp; lock_out(&lk);
  TRY("video ports", dec->get(dec, P_VIDEO_INIT, init));
  first_port = init[3];
  LOG("[video] %u ports from %u", init[2], init[3]);
  for (u32 i = 0; i < 2; i++) {
    u32 *p = port[i];
    memset(p, 0, sizeof port[i]);
    p[0] = 0x60; p[2] = first_port + i;
    TRY("port settings", dec->get(dec, P_PORT, p));
    show_port("as it was", p);
    p[12] = (u32)w; p[13] = (u32)h;
    if (i) { p[14] = (u32)((w + 31) & ~31); p[15] = (u32)((h + 31) & ~31); p[20] = NV12; }
    TRY("port settings wanted", dec->set(dec, P_PORT, p));
  }
  u32 f[7] = { 0x1C, 0, first_port + 1, 0, 0, NV12, 0 };
  int e = dec->set(dec, P_FORMAT, f);
  LOG("[video] output colour NV12: %x", e);
  unit[2] = first_port;
  e = dec->get(dec, P_STORE_UNIT, unit);
  if (!e) { unit[3] = 0; e = dec->set(dec, P_STORE_UNIT, unit); }
  LOG("[video] whole pictures at a time: %x", e);
  for (u32 i = 0; i < 2; i++) { port[i][0] = 0x60; port[i][2] = first_port + i; TRY("port settings read back", dec->get(dec, P_PORT, port[i])); show_port("now", port[i]); }
  if (port[0][4] > MOST || port[1][4] > MOST || !port[0][4] || !port[1][4]) { LOG("[video] a number of buffers that cannot be"); return 0; }

  if (go_to(STATE_IDLE, "idle")) return 0;
  for (u32 k = 0; k < 2; k++) for (u32 i = 0; i < port[k][4]; i++) {
    omx_buffer *b = 0;
    int r = dec->allocate(dec, &b, first_port + k, 0, port[k][6]);
    if (r || !b) { LOG("[video] buffer %u of port %u: %x", i, first_port + k, r); return 0; }
    if (!i) LOG("[video] buffers of port %u: header size %x version %x, %u bytes at %x", first_port + k, b->size, b->version, b->room, (u32)b->data);
    (k ? out_all : in_all)[i] = b;
    if (!k) { lock_in(&lk); in_free[in_put++ % MOST] = b; lock_out(&lk); }
  }
  if (!reached(STATE_IDLE, "idle")) return 0;
  if (go_to(STATE_RUN, "running") || !reached(STATE_RUN, "running")) return 0;
  lock_in(&lk); picture_mode = 1; lock_out(&lk);
  for (u32 i = 0; i < port[1][4]; i++) {
    int r = dec->fill(dec, out_all[i]);
    if (r) { LOG("[video] giving output buffer %u: %x", i, r); return 0; }
  }
  LOG("[video] the decoder runs");
  return 1;
}

static volatile int ending, closed, there;             /* there: this unit has the decoder */
static volatile u32 hidden_at;                         /* since when the film's place is not on the screen; 0: it is */
void video_seen(int on) { u32 t = GetTickCount(); hidden_at = on ? 0 : hidden_at ? hidden_at : t ? t : 1; }
static int hidden(u32 ms) { u32 t = hidden_at; return t && GetTickCount() - t > ms; }
static int looked_at(void) { return player_is_parked() && !hidden(5000); }      /* a change from half to full screen hides it for a moment only */

/* Pictures that wait for their time fill the decoder, and with the film paused for as long as that lasts: no fault of the decoder. *gone: there was
 * a jump meanwhile, or nobody looks any more */
static omx_buffer *free_input(u32 epoch, int *gone)
{
  for (u32 t = GetTickCount(); GetTickCount() - t < 1000; ) {
    omx_buffer *b = 0;
    pcm_now p;
    int full = 1;
    lock_in(&lk);
    if (in_got != in_put) b = in_free[in_got++ % MOST];
    for (int i = 0; i < KEEP; i++) full &= pic[i].state != 0;
    lock_out(&lk);
    if (b) return b;
    pcm_where(&p);
    if (ending || p.epoch != epoch || !looked_at()) { *gone = 1; return 0; }
    if (full) t = GetTickCount();
    WaitForSingleObject(room, 50);
  }
  LOG("[video] the decoder has not taken a picture for a second");
  return 0;
}


/* ---- one picture into it, in pieces if it is larger than a buffer ---- */
static int give(const vpic *v)                         /* 1 done, 0 not taken, -1 not wanted any more */
{
  u32 at = 0;
  int gone = 0;
  u64 us = (u64)((v->epoch & 1023u) * 4000000u + v->pts) * 1000u;      /* a time that no other epoch has nearby; jumps of the time are no matter to a decoder */
  lock_in(&lk);
  if (times_n == TIMES) { memmove(times, times + 1, sizeof times - sizeof times[0]); times_n--; }
  times[times_n].lo = (u32)us; times[times_n].epoch = v->epoch; times[times_n].pts = v->pts; times_n++;
  lock_out(&lk);
  while (at < v->n) {
    omx_buffer *q = free_input(v->epoch, &gone);
    if (!q) return gone ? -1 : 0;
    u32 n = v->n - at;
    if (n > q->room) n = q->room;
    copy_fast(q->data, v->p + at, n);
    at += n;
    q->filled = n; q->offset = 0; q->ticks = 0; q->time_lo = (u32)us; q->time_hi = (u32)(us >> 32);
    q->flags = at == v->n ? FLAG_END_OF_FRAME : 0;
    int e;
    for (int i = 0; (e = dec->empty(dec, q)) == TRY_LATER && i < 100; i++) Sleep(5);
    if (e) {
      LOG("[video] the decoder does not take %u bytes: %x", n, e);
      lock_in(&lk); in_free[in_put++ % MOST] = q; lock_out(&lk);
      return 0;
    }
  }
  fed++;
  return 1;
}

/* ---- care: this decoder is shared with the car's own programs, and a unit has restarted before while an app was at it. A small file is written
 * before it is opened, straight to the disk, and taken away when it has run for a while. Is it still there at the next start, then the decoder is
 * left alone until the user wants it all the same: no unit restarts again and again ---- */
static int marked;
static void marker(wchar_t *w)
{
  int i = 0;
  for (; g_data[i] && i < 300; i++) w[i] = (wchar_t)g_data[i];
  for (const char *t = "\\decoder.try"; *t; t++) w[i++] = (wchar_t)*t;
  w[i] = 0;
}
static void mark(int on)
{
  wchar_t w[320];
  DWORD put;
  if (on == marked) return;
  marked = on;
  marker(w);
  if (!on) { DeleteFileW(w); return; }
  HANDLE h = CreateFileW(w, GENERIC_WRITE, 0, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL | 0x80000000u, 0);     /* FILE_FLAG_WRITE_THROUGH */
  if (h == INVALID_HANDLE_VALUE) return;
  WriteFile(h, "1", 1, &put, 0);
  FlushFileBuffers(h);
  CloseHandle(h);
}

/* ---- the app's own decoder ---- */
static int free_picture(u32 epoch);
static int rooms(u32 need);
static u32 own_n, own_left, own_sum, own_top;          /* pictures decoded and left out; ms for them, and the most for one */

static void urgency(int priority)                      /* of this thread. Work on the processor must not hold up the window: as urgent as that, no more */
{
  static int (*set)(HANDLE, int);
  if (!set) set = dll_function(dll_load("coredll.dll"), "CeSetThreadPriority");
  if (set) set((HANDLE)(size_t)65, priority);          /* 65: GetCurrentThread() */
}

static void join(u8 *to, const u8 *u, const u8 *v, u32 n)      /* n pairs */
{
  for (; n >= 4 && !(((size_t)to | (size_t)u | (size_t)v) & 3); n -= 4, to += 8, u += 4, v += 4) {
    u32 a = *(const u32 *)u, b = *(const u32 *)v;
    ((u32 *)to)[0] = (a & 0xFF) | (b & 0xFF) << 8 | (a & 0xFF00) << 8 | (b & 0xFF00) << 16;
    ((u32 *)to)[1] = (a >> 16 & 0xFF) | (b >> 8 & 0xFF00) | (a >> 8 & 0xFF0000) | (b & 0xFF000000u);
  }
  while (n--) { *to++ = *u++; *to++ = *v++; }
}

/* 1 done or not needed, 0 broken: on from a whole picture, -1 not wanted any more. behind: ms after its time; caught: it has kept up before */
static int own_give(const vpic *v, int behind, int caught)
{
  own_picture o;
  u32 t = GetTickCount(), w, h;
  int to, r;
  if (behind > (caught ? 100 : 200) && own_spare(v->p, v->n)) { own_left++; return 1; }      /* the quickest way to catch up: what no other picture needs */
  own_quick(behind > 40);
  r = own_decode(v->p, v->n, &o);
  t = GetTickCount() - t;
  own_sum += t; if (t > own_top) own_top = t;
  if (++own_n % 750 == 0) { LOG("[video] own decoder: %u ms for a picture on average, %u at most, %u left out", own_sum / 750, own_top, own_left); own_sum = own_top = own_left = 0; }
  if (r <= 0) return r + 1;
  if (!caught && behind > 400) return 1;               /* only on the way to the place of a jump */
  w = (u32)o.w; h = (u32)o.h & ~1u;
  if (w & 1 || !rooms(w * h * 3 / 2)) return 0;
  while ((to = free_picture(v->epoch)) < 0) {          /* all wait for their time */
    pcm_now p;
    pcm_where(&p);
    if (ending || p.epoch != v->epoch || !looked_at()) return -1;
    Sleep(4);
  }
  u8 *at = pic[to].y;
  for (u32 i = 0; i < h; i++, at += w) copy_fast(at, o.y + (int)i * o.y_row, w);
  for (u32 i = 0; i < h / 2; i++, at += w) join(at, o.u + (int)i * o.uv_row, o.v + (int)i * o.uv_row, w / 2);
  lock_in(&lk);
  pic[to].epoch = v->epoch; pic[to].pts = v->pts; pic[to].state = 2; pic_w = (int)w; pic_h = (int)h;
  lock_out(&lk);
  pictures++;
  return 1;
}

/* ---- the thread that feeds them ---- */
enum { NOTHING, OWN, CARS };
static void decoder(void *unused)
{
  static vpic v;
  wchar_t w[320];
  int open = NOTHING, bad = 0, gate = 1, tries = 0, caught = 0, car = -1, slow = 0, wish = -1, own_bad = 0, held = 0;      /* car: 1 its decoder can be used, 0 not, -1 not looked at yet */
  u32 opened = 0, came = 0, used = 0, epoch = 0, passed = 0, slow_at = 0, left_out = 0, told_at = 0;
  (void)unused;
  touch_stack(OWN_STACK_PAGES);
  player_pictures(PIC_OK);
  there = 1;
  for (;;) {
    int want = NOTHING;
    if (open == OWN && (ending || (GetTickCount() - used > 8000 && (!player_is_film() || hidden(20000))))) { LOG("[video] own decoder closed, it had %u kB at most", own_most() >> 10); own_close(); open = NOTHING; }
    if (ending) { shut(); if (!held) mark(0); closed = 1; return; }
    if (wish != g_set.decoder) {
      wish = g_set.decoder; slow = 0; own_bad = 0; tries = 0;
      if (wish == 2 && car == 0) { held = 0; mark(0); car = -1; }      /* chosen by hand: tried once more, whatever was before */
    }
    if (player_dared()) { LOG("[video] the user wants it to be tried again"); own_bad = slow = tries = 0; player_pictures(PIC_OK); player_act("again"); }
    if (open == CARS && GetTickCount() - told_at > 30000) {
      static u32 f, o, s, l;
      if (told_at) LOG("[video] in %u ms: %u pictures given, %u came out, %u shown, %u late, %u left out; %u wait", GetTickCount() - told_at, fed - f, pictures - o, shown_n - s, late_n - l, left_out, vq_waiting());
      told_at = GetTickCount(); f = fed; o = pictures; s = shown_n; l = late_n;
    }
    if (open == CARS) {
      if (marked && pictures - came >= 30 && GetTickCount() - opened > 5000) mark(0);
      if (fed >= 40 && pictures == came && GetTickCount() - opened > 6000) { LOG("[video] %u pictures went in and none has come out", fed); shut(); mark(0); open = NOTHING; car = 0; }
      if (open && GetTickCount() - used > 8000 && (!player_is_film() || hidden(20000))) { shut(); mark(0); open = NOTHING; }      /* the car's own programs may want it */
    }
    /* while the car drives, or the app is not to be seen, there is no picture: what waits is thrown away as its time comes, so that one is there again soon after a stop */
    pcm_now p;
    pcm_where(&p);
    if (!vq_take(&v)) { Sleep(5); continue; }
    if (v.epoch != p.epoch) continue;
    if (v.epoch != epoch) { epoch = v.epoch; gate = 1; passed = 0; caught = 0; }
    if (!hidden(20000)) used = GetTickCount();
    if (!looked_at()) {
      gate = 1;
      while (!ending && !looked_at()) { pcm_where(&p); if (p.epoch != v.epoch || (p.begun && (int)(v.pts - p.ms) < 1500)) break; Sleep(20); }
      if (!looked_at()) continue;
    }
    /* which of the two */
    want = wish == 2 || (wish == 0 && (slow >= 3 || v.w * v.h > 1024 * 576 + 1024 * 32)) || own_bad ? CARS : OWN;      /* HD is far too much for the processor: the car's at once */
    if (want == CARS && car < 0) {
      car = look_for_it();
      if (!car) LOG("[video] this unit has no decoder of its own that can be used here");
      marker(w);
      if (car && ihu_file_exists(w)) { car = 0; held = marked = 1; LOG("[video] the last run ended while the car's decoder was starting: it is left alone until it is chosen in the settings again"); }
    }
    if (want == CARS && !car) want = OWN;
    if (want == OWN && own_bad) { player_pictures(PIC_BAD); continue; }
    if (open && open != want) { LOG("[video] now the %s decoder", want == OWN ? "app's own" : "car's"); if (open == OWN) own_close(); else { shut(); mark(0); } open = NOTHING; gate = 1; tries = 0; }

    int whole = own_whole(v.p, v.n), behind = p.begun ? (int)(p.ms - v.pts) : 0;
    if (gate && !whole) { passed++; continue; }
    if (!gate && whole && behind > 1500) LOG("[video] the decoder is %u ms behind", (u32)behind);
    /* after a jump the stream begins some seconds before the place: those pictures only go through the decoder, which is far faster than the film */
    if (gate) caught = 0; else if (p.begun && behind < 200) caught = 1;
    if (behind > (caught ? open == CARS ? 1500 : 700 : 6000) && !whole) {    /* it does not keep up: from the next whole picture on */
      gate = 1; late_n++;
      if (open == CARS) LOG("[video] the car's decoder is %u ms behind: the picture stands until the next whole one", (u32)behind);
      if (open == OWN && caught) {
        if (GetTickCount() - slow_at > 60000) slow = 0;
        if (!slow++) slow_at = GetTickCount();
        LOG("[video] the app's own decoder does not keep up (%d)", slow);
        if (slow >= 3 && (wish == 1 || !car)) { slow = 0; player_slow(); }
      }
      continue;
    }
    if (gate && passed) LOG("[video] %u pictures were passed over up to a whole one", passed);
    gate = 0; passed = 0;

    if (want == OWN) {
      if (!open) {
        urgency(251);
        if (!own_open()) { LOG("[video] no memory for the app's own decoder"); own_close(); own_bad = 1; gate = 1; continue; }
        open = OWN; bad = 0;
        LOG("[video] own decoder, %dx%d", v.w, v.h);
        player_pictures(PIC_OK);
      }
      int r = own_give(&v, behind, caught);
      if (r > 0) { bad = 0; continue; }
      gate = 1;
      if (!r) { if (!bad++) LOG("[video] a picture that cannot be decoded: on from the next whole one"); if (bad > 20) { LOG("[video] this film is nothing for the app's own decoder"); own_close(); open = NOTHING; own_bad = 1; } }
      continue;
    }
    if (open && (v.w != now.w || v.h != now.h)) { LOG("[video] another size"); shut(); open = NOTHING; }
    if (!open) {
      urgency(246);
      marked = 0; mark(1);
      now.w = v.w; now.h = v.h; opened = GetTickCount(); came = pictures;
      LOG("[video] opening the car's decoder for %dx%d", v.w, v.h);
      if (!open_decoder(v.w, v.h)) {
        shut(); mark(0); gate = 1;
        if (++tries >= 3) { LOG("[video] the car's decoder cannot be opened"); car = 0; } else Sleep(1500);
        continue;
      }
      open = CARS; bad = 0;
      player_pictures(PIC_OK);
    }
    /* how many pictures the decoder takes in before one comes out is its own affair; the list of their times must not run over because of it */
    for (u32 t = GetTickCount(); times_n >= TIMES - 8 && GetTickCount() - t < 1000 && !ending && looked_at(); Sleep(5)) { pcm_where(&p); if (p.epoch != v.epoch) break; }
    if (p.epoch != v.epoch) continue;
    /* the decoder holds some pictures itself: what goes in now is seen a few tenths of a second later. So it is helped before anything is late */
    if (p.begun && behind > -120 && own_spare(v.p, v.n)) { if (++left_out % 100 == 1) LOG("[video] helping the car's decoder, %d ms behind: %u pictures that no other needs were left out", behind, left_out); continue; }
    int given = give(&v);
    if (given < 0) { gate = 1; continue; }             /* one is missing now: on from a whole picture */
    bad = given ? 0 : bad + 1;
    {                                                  /* pictures go in, there is room for them, and none has come out for long: it hangs */
      static u32 had, since, had_fed;
      int full = 1;
      lock_in(&lk);
      for (int i = 0; i < KEEP; i++) full &= pic[i].state != 0;
      lock_out(&lk);
      if (pictures != had || full || p.dry || had_fed > fed) { had = pictures; since = GetTickCount(); had_fed = fed; }
      else if (GetTickCount() - since > 2500 && fed - had_fed > 40) { LOG("[video] nothing has come out of the car's decoder for %u ms", GetTickCount() - since); since = GetTickCount(); had_fed = fed; broken = 100; }
    }
    if (bad > 3 || broken > 20 || kept_back > 1) {
      LOG("[video] the car's decoder is started anew");
      shut(); open = NOTHING; gate = 1; broken = 0;
      if (++tries >= 4) { LOG("[video] and that did not help"); mark(0); car = 0; }
    }
    if (pictures - came > 500) tries = 0;
  }
}

/* ---- the thread that takes the pictures ---- */
static int free_picture(u32 epoch)                     /* one to fill, or -1 */
{
  int r = -1;
  pcm_now p;
  pcm_where(&p);
  lock_in(&lk);
  for (int i = 0; i < KEEP; i++) {
    if (pic[i].state == 2 && (pic[i].epoch != epoch || (p.begun && p.epoch == epoch && (int)(p.ms - pic[i].pts) > 400))) pic[i].state = 0;      /* its time is long over: nothing is drawn just now */
    if (!pic[i].state) r = i;
  }
  if (r >= 0) pic[r].state = 1;
  lock_out(&lk);
  return r;
}

static int rooms(u32 need)                             /* 1: each has that much memory */
{
  if (pic_room == need) return 1;
  lock_in(&lk); pic_room = 0; pic_w = pic_h = 0; lock_out(&lk);      /* from here on video_take gives nothing, and lets go of what it has */
  for (u32 t = GetTickCount(); ; Sleep(5)) {           /* the one on the screen may be on its way into OpenGL: it goes with the next */
    int busy = 0;
    lock_in(&lk);
    for (int i = 0; i < KEEP; i++) { if (pic[i].state == 2) pic[i].state = 0; busy |= pic[i].state == 3; }
    lock_out(&lk);
    if (!busy || GetTickCount() - t > 300) break;
  }
  for (int i = 0; i < KEEP; i++) {
    u8 *old = pic[i].y;
    lock_in(&lk); pic[i].state = 0; pic[i].y = 0; lock_out(&lk);
    if (old) ihu_free(old);
  }
  for (int i = 0; i < KEEP; i++) if (!(pic[i].y = ihu_alloc(need))) { LOG("[video] no memory for the pictures"); return 0; }
  pic_room = need;
  return 1;
}

static int time_for(const omx_buffer *b, u32 *epoch, u32 *pts)      /* whose picture this is */
{
  static u32 through, lost;
  int at = -1, least = 0;
  lock_in(&lk);
  for (int i = 0; i < times_n; i++) {
    if (times[i].lo == b->time_lo) at = i;
    if (times[i].epoch == times[0].epoch && (int)(times[i].pts - times[least].pts) < 0) least = i;
  }
  if (times_n) {
    if (at >= 0) through++; else { lost++; at = least; }
    if (through + lost == 30) LOG("[video] the times of %u of the first 30 pictures came through the decoder", through);
    *epoch = times[at].epoch; *pts = times[at].pts;
    int k = 0;                                         /* it goes, and with it whatever is far behind it: pictures that never came out */
    for (int i = 0; i < times_n; i++) if (i != at && times[i].epoch == *epoch && (int)(*pts - times[i].pts) < 1000) times[k++] = times[i]; else if (i > at && times[i].epoch != *epoch) times[k++] = times[i];
    times_n = k;
  }
  lock_out(&lk);
  return at >= 0;
}

static void keep(const omx_buffer *b)
{
  static u32 slow, most, sum, count, back, out_epoch, out_pts;
  u32 row = port[1][14], rows = port[1][15] ? port[1][15] : port[1][13], w = (u32)now.w, h = (u32)now.h & ~1u, epoch = 0, pts = 0, t;
  int to;
  if (!row) row = (w + 31) & ~31u;
  if (!b->data || w > row || h > rows || (b->room && (b->offset > b->room || row * rows + row * h / 2 > b->room - b->offset))) { static int told; if (told++ < 5) LOG("[video] a picture smaller than it should be: %u bytes, row %u, rows %u", b->room, row, rows); return; }
  if (!time_for(b, &epoch, &pts)) return;
  if (epoch == out_epoch && (int)(pts - out_pts) < 0 && back++ < 3) LOG("[video] a picture comes out before an earlier one: they are put in order here");
  out_epoch = epoch; out_pts = pts;
  {                                                    /* its time is over already: copying it would only make the next one late as well */
    pcm_now p;
    pcm_where(&p);
    static int skipped;                                /* never many one after the other: a late picture is better than none */
    if (p.begun && p.epoch == epoch && (int)(p.ms - pts) > 120 && skipped < 1) { skipped++; late_n++; pictures++; return; }
    skipped = 0;
  }
  int half = w > 1280 && !(w & 7);
  u32 ow = half ? w / 2 : w, oh = half ? h / 2 & ~1u : h;
  if (!rooms(ow * oh * 3 / 2)) return;
  while ((to = free_picture(epoch)) < 0) {             /* all wait for their time: so does the decoder */
    pcm_now p;
    pcm_where(&p);
    if (!picture_mode || p.epoch != epoch) return;
    Sleep(4);
  }
  t = GetTickCount();
  const u8 *y = b->data + b->offset, *uv = y + row * rows;
  u8 *o = pic[to].y;
  if (half) {                                          /* a line first comes into the processor's own memory: reading the decoder's is what takes long */
    static u32 line[4096 / 4];
    if (w > sizeof line) { lock_in(&lk); pic[to].state = 0; lock_out(&lk); return; }
    for (u32 i = 0; i < oh; i++, y += 2 * row, o += ow) { copy_fast((u8 *)line, y, w); halve_y(o, (const u8 *)line, w); }
    for (u32 i = 0; i < oh / 2; i++, uv += 2 * row, o += ow) { copy_fast((u8 *)line, uv, w); halve_uv(o, (const u8 *)line, w); }
  } else {
    for (u32 i = 0; i < h; i++, y += row, o += w) copy_fast(o, y, w);
    for (u32 i = 0; i < h / 2; i++, uv += row, o += w) copy_fast(o, uv, w);
  }
  lock_in(&lk);
  pic[to].epoch = epoch; pic[to].pts = pts; pic[to].state = 2; pic_w = (int)ow; pic_h = (int)oh;
  lock_out(&lk);
  pictures++;
  t = GetTickCount() - t;
  if (t > most) most = t;
  sum += t; slow += t > 20;
  if (++count == 1500) { LOG("[video] taking a picture over: %u ms on average, %u at most, %u of 1500 over 20 ms", sum / 1500, most, slow); count = sum = most = slow = 0; }
}

static void taker(void *unused)
{
  (void)unused;
  touch_stack(8);
  for (;;) {
    WaitForSingleObject(filled_event, 250);
    for (;;) {
      omx_buffer *b = 0;
      omx *d = 0;
      lock_in(&lk);
      if (!picture_mode) { out_got = out_put; taking = 0; }
      else if (out_got != out_put) { b = out_full[out_got++ % 64]; d = dec; taking = b && d; }
      lock_out(&lk);
      if (!b) break;
      if (!d) continue;
      if (b->filled) {
        if (!ready_told) { ready_told = 1; LOG("[video] the first picture has come out: %u bytes, flags %x", b->filled, b->flags); }
        broken = 0;                                    /* it copes */
        keep(b);
      }
      b->filled = 0; b->offset = 0; b->flags = 0;
      lock_in(&lk);
      int still_on = picture_mode && dec == d;
      if (!still_on) taking = 0;
      lock_out(&lk);
      if (!still_on) continue;
      int e;
      for (int i = 0; (e = d->fill(d, b)) == TRY_LATER && picture_mode && i < 20; i++) Sleep(5);
      if (e && picture_mode) { kept_back++; LOG("[video] giving an output buffer back: %x", e); }
      lock_in(&lk); taking = 0; lock_out(&lk);
    }
  }
}

/* ---- the drawing thread, and the window's timer ---- */
#define EARLY 12                                       /* ms: half the time between two looks */
static u32 last_epoch, last_pts;                       /* the picture on the screen */
static int best(const pcm_now *p)                      /* under the lock: the latest whose time has come, or -1 */
{
  int r = -1;
  for (int i = 0; i < KEEP; i++)                       /* left over from before nobody looked */
    if (pic[i].state == 2 && pic[i].epoch == p->epoch && (int)(p->ms - pic[i].pts) > 1000) pic[i].state = 0;
  if (last_epoch == p->epoch) for (int i = 0; i < KEEP; i++)      /* the own decoder gives them in the order of the stream: one that is due before the one on the screen came too late */
    if (pic[i].state == 2 && pic[i].epoch == last_epoch && (int)(pic[i].pts - last_pts) <= 0) { pic[i].state = 0; late_n++; }
  for (int i = 0; i < KEEP; i++)
    if (pic[i].state == 2 && pic[i].epoch == p->epoch && (int)(pic[i].pts - p->ms) <= EARLY && (r < 0 || (int)(pic[i].pts - pic[r].pts) > 0)) r = i;
  return r;
}

int video_due(void)
{
  pcm_now p;
  int r;
  if (!room) return 0;
  pcm_where(&p);
  if (!p.begun) return 0;
  lock_in(&lk); r = best(&p) >= 0; lock_out(&lk);
  return r;
}

const u8 *video_take(const u8 **uv, int *w, int *h, int *fresh)
{
  const u8 *r = 0;
  pcm_now p;
  int i, k;
  if (!room) return 0;
  pcm_where(&p);
  lock_in(&lk);
  k = p.begun ? best(&p) : -1;
  if (k >= 0) {
    for (i = 0; i < KEEP; i++) if (i != k && (pic[i].state == 3 || (pic[i].state == 2 && (pic[i].epoch != p.epoch || (int)(pic[i].pts - pic[k].pts) < 0)))) { late_n += pic[i].state == 2; pic[i].state = 0; }
    pic[k].state = 3; *fresh = 1; shown_n++; last_epoch = pic[k].epoch; last_pts = pic[k].pts;
  } else for (i = 0; i < KEEP; i++) if (pic[i].state == 3) { if (pic_w) k = i; else pic[i].state = 0; }      /* the last one stays until the next, also over a jump */
  if (k >= 0) { r = pic[k].y; *w = pic_w; *h = pic_h; *uv = r + pic_w * pic_h; }
  lock_out(&lk);
  return r;
}

void video_start(void)
{
  lock_init(&lk);
  state_event = CreateEventW(0, 0, 0, 0); filled_event = CreateEventW(0, 0, 0, 0); room = CreateEventW(0, 0, 0, 0);
  pl_thread_at(decoder, 0, 246);
  pl_thread_at(taker, 0, 246);
}

void video_end(u32 ms)
{
  if (!room) return;
  ending = 1;
  u32 t = GetTickCount();
  while (there && !closed && GetTickCount() - t < ms) Sleep(10);
  if (there) LOG("[video] the app leaves: the decoder %s after %u ms", closed ? "is closed" : "IS STILL OPEN", GetTickCount() - t);
}
