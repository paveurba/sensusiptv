/* sound.c - the car's sound: asks for it when something shall play, gives way when the car hands it to another source, and plays what
 * flow.c has. Its clock is what the pictures follow. (After Android Auto+, where this way of doing it runs in a car.) */
#include "unit.h"
#include "media/flow.h"

typedef struct { WORD tag, channels; DWORD rate, bytes_per_second; WORD block, bits, extra; } wave_format;
typedef struct wave_header { char *data; DWORD length, recorded, user, flags, loops; struct wave_header *next; DWORD reserved; } wave_header;
#define DONE 1
#define FRAMES 480                                     /* 10 ms */
#define BUFFERS 6
#define IDLE_CLOSE 15000u                              /* so long paused, and the output is closed; the sound stays ours, as with the car's own sources */
static short samples[BUFFERS][FRAMES * 2];
static wave_header header[BUFFERS];
volatile int sound_ours;

/* ---- whose the sound is ---- */
typedef unsigned char (*member)(void *);               /* a bool member function: only the low byte counts */
static void *resources, *media;
static member ask, stopped;
static unsigned char (*device_id)(void *, int, DWORD *), (*mute)(void *, int);

/* AbstractQVICIFResourceStatCallBack: a destructor and 13 calls, each with one answer. They may come on any thread; the answers to a question
 * come on ours, before the question returns. */
static void nothing(void *self, int a) { (void)self; (void)a; }
static void is_ours(void *self, int a) { (void)self; sound_ours = (a & 0xFF) != 0; }
static void given_back(void *self, int a) { (void)self; (void)a; sound_ours = 0; }
#define N (void *)nothing
static void *const calls[14] = { N, N, N, N, (void *)is_ours, (void *)given_back, (void *)is_ours, N, N, N, N, N, N, N };
static const void *const listener[1] = { calls };

static int find_owner(void)
{
  void *(*stat)(void) = qvi("?GetInstance@QVICIFResourceStat@@SAPAV1@XZ");
  void *(*med)(void) = qvi("?GetInstance@QVICIFMedia@@SAPAV1@XZ");
  unsigned char (*listen)(void *, const void *) = qvi("?SetOnEventCallback@QVICIFResourceStat@@QAA_NPAVAbstractQVICIFResourceStatCallBack@@@Z");
  int (*priority)(void *) = qvi("?GetAudioPriority@QVICIFResourceStat@@QBA?AW4QVICIF_AUDIO_PRIORITY@QtVictoriaIF_Common@@XZ");
  ask = qvi("?RequestAudioOutputEntertainment@QVICIFResourceStat@@QBA_NXZ");
  stopped = qvi("?ReportStoppedOutEntertainment@QVICIFResourceStat@@QBA_NXZ");
  device_id = qvi("?GetWaveDeviceId@QVICIFMedia@@QBA_NW4QVICIF_SOUND_WAVE_DEVICE_TYPE@1@PAK@Z");
  mute = qvi("?RequestSetMuteStatus@QVICIFMedia@@QAA_N_N@Z");
  if (!stat || !med || !listen || !ask || !stopped || !device_id || !mute) return 0;
  if (!(resources = stat()) || !(media = med())) return 0;
  int heard = listen(resources, listener) & 0xFF;
  LOG("[sound] audio priority %d (0 is media), the car's answers are heard: %d", priority ? priority(resources) : -1, heard);
  return heard;
}

/* ---- playing ---- */
static int (*w_open)(HANDLE *, UINT, const wave_format *, DWORD, DWORD, DWORD);
static int (*w_prepare)(HANDLE, wave_header *, UINT), (*w_unprepare)(HANDLE, wave_header *, UINT), (*w_write)(HANDLE, wave_header *, UINT);
static int (*w_reset)(HANDLE), (*w_close)(HANDLE);

/* 48000 samples a second made into 44100, if the output wants that: a straight line between two is enough here. How many of `room` it made */
static u32 slower(short *out, u32 room)
{
  static short have[FRAMES * 2 + 2];
  static u32 n, at, pos;                               /* pairs there, the next one, and how far after it, in 1/65536 */
  const u32 step = (48000u << 16) / 44100u;
  u32 k = 0;
  while (k < room) {
    if (at + 1 >= n) {
      short l = n ? have[2 * (n - 1)] : 0, r = n ? have[2 * (n - 1) + 1] : 0;
      int got;
      have[0] = l; have[1] = r;
      if ((got = pcm_take(have + 2, FRAMES)) == 0) { n = 0; at = pos = 0; break; }
      at = at + 1 > n ? at + 1 - n : 0; n = (u32)got + 1;
      if (at + 1 >= n) continue;
    }
    for (int c = 0; c < 2; c++) { int a = have[2 * at + (u32)c], b = have[2 * at + 2 + (u32)c]; out[2 * k + (u32)c] = (short)(a + ((b - a) * (int)(pos >> 8) >> 8)); }
    k++; pos += step; at += pos >> 16; pos &= 0xFFFF;
  }
  return k;
}

static int play_on(void)                               /* until the sound is not ours any more, or nothing has played for a while; 0: it does not work */
{
  static const DWORD tries[] = { 48000, 44100 };
  HANDLE out = 0;
  DWORD device = 0xFFFFFFFFu;
  u32 written = 0, asked = GetTickCount(), idle = asked, dry = 0;
  int e = 0, result = 1, k, ok = device_id(media, 4, &device) & 0xFF;
  if (!ok) device = 0xFFFFFFFFu;
  for (k = 0; k < 2; k++) {
    wave_format f = { 1, 2, tries[k], tries[k] * 4, 4, 16, 0 };
    e = w_open(&out, device, &f, 0, 0, 0);
    LOG("[sound] waveOutOpen, device %d, %u Hz: %d (0 is good)", (int)device, tries[k], e);
    if (!e) break;
  }
  if (e) return 0;
  for (int i = 0; i < BUFFERS; i++) {
    memset(&header[i], 0, sizeof header[i]);
    header[i].data = (char *)samples[i]; header[i].length = FRAMES * 4;
    if ((e = w_prepare(out, &header[i], sizeof header[i]))) { LOG("[sound] waveOutPrepareHeader: %d", e); w_close(out); return 0; }
    header[i].flags |= DONE;
  }
  LOG("[sound] mute off: %d", mute(media, 0) & 0xFF);
  pcm_late((BUFFERS - 1) * 10);
  for (int i = 0; ; i = (i + 1) % BUFFERS) {
    u32 t = GetTickCount();
    volatile DWORD *flags = &header[i].flags;
    if (written > BUFFERS) { int all = 1; for (int j = 0; j < BUFFERS; j++) all &= (int)(*(volatile DWORD *)&header[j].flags & DONE); if (all) dry++; }
    while (!(*flags & DONE)) {
      if (GetTickCount() - t > 3000) { LOG("[sound] the output has stopped taking anything"); result = 0; goto done; }
      if (!sound_ours) break;
      Sleep(3);
    }
    if (!sound_ours) break;                            /* first: asking again would take the sound back from whoever has just got it */
    if (GetTickCount() - asked > 1000) { ask(resources); asked = GetTickCount(); if (!sound_ours) break; }
    u32 n = tries[k] == 48000 ? (u32)pcm_take(samples[i], FRAMES) : slower(samples[i], FRAMES);
    if (n < FRAMES) memset(samples[i] + n * 2, 0, (FRAMES - n) * 4);
    if (n || player_wants_sound()) idle = GetTickCount();
    if (GetTickCount() - idle > IDLE_CLOSE) break;
    header[i].flags &= ~(DWORD)DONE;
    if ((e = w_write(out, &header[i], sizeof header[i]))) { LOG("[sound] waveOutWrite: %d", e); result = 0; break; }
    written++;
  }
done:
  if (w_reset) w_reset(out);
  if (w_unprepare) for (int i = 0; i < BUFFERS; i++) w_unprepare(out, &header[i], sizeof header[i]);
  LOG("[sound] waveOutClose: %d, %u ms were played, the output ran dry %u times", w_close(out), written * 10, dry);
  return result;
}

static void sound_thread(void *unused)
{
  int failed = 0, had = 0, refused = 0;
  (void)unused;
  touch_stack(4);
  Sleep(1200);
  HANDLE dll = dll_load("coredll.dll");
  w_open = dll_function(dll, "waveOutOpen"); w_close = dll_function(dll, "waveOutClose");
  w_prepare = dll_function(dll, "waveOutPrepareHeader"); w_unprepare = dll_function(dll, "waveOutUnprepareHeader");
  w_write = dll_function(dll, "waveOutWrite"); w_reset = dll_function(dll, "waveOutReset");
  if (!find_owner() || !w_open || !w_close || !w_prepare || !w_write) { LOG("[sound] nobody to ask for the car's sound: there will be none"); return; }
  for (;; Sleep(20)) {
    if (had && !sound_ours) { had = 0; LOG("[sound] another source has the sound, the car is told: %d", stopped(resources) & 0xFF); player_sound(0); }
    if (!had && sound_ours) { had = 1; LOG("[sound] the sound is ours"); player_sound(1); }      /* also when the car gives it back after a call */
    if (!player_wants_sound()) { refused = 0; continue; }
    if (!sound_ours) {
      int r = ask(resources) & 0xFF;
      for (int i = 0; i < 20 && !sound_ours; i++) Sleep(25);
      if (sound_ours) continue;
      if (++refused == 3) { LOG("[sound] the car does not give us its sound (%d)", r); player_sound(1); player_sound(-1); refused = 0; }
      continue;
    }
    refused = 0;
    if (!had) continue;
    if (failed > 5) { Sleep(1000); failed--; }
    failed = play_on() ? 0 : failed + 1;
    if (failed) Sleep(500);
  }
}
void sound_start(void) { pl_thread_at(sound_thread, 0, 235); }
