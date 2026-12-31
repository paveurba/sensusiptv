/* unit.h - what the files that talk to the unit share. Everything here is C; the window is C++ (shell.cpp, permit.cpp). */
#pragma once
#include <ihu/ihu.h>
#ifdef __cplusplus
extern "C" {
#endif
#include "util/util.h"
#include "platform/platform.h"
#include "app.h"
/* What is logged may be sent away: no name, title, server, address or number of anybody in it. */
#define LOG(...) pl_log(__VA_ARGS__)

typedef struct { int cs[8]; } lock;                    /* CRITICAL_SECTION */
#define lock_init(l) InitializeCriticalSection(l)
#define lock_in(l) EnterCriticalSection(l)
#define lock_out(l) LeaveCriticalSection(l)

/* ---- help.c ---- */
void *dll_function(HANDLE dll, const char *name);      /* with a line in the log if it is not there */
HANDLE dll_load(const char *name);
void *qvi(const char *name);                           /* a function of QtVictoriaIF.dll */
extern void *(*copy_fast)(void *, const void *, size_t);    /* the unit's own memcpy */
void touch_stack(int pages);                           /* before a function with large frames runs on a thread */
void crash_watch(void);                                /* a crash of ours gets a line in the log */

/* ---- video.c ---- */
void video_start(void);                                /* once: its threads, which do the rest by themselves */
void video_end(u32 ms);                                /* the app is leaving: waits this long at most until the decoder is closed */
int video_due(void);                                   /* 1: the time has come for a picture that is not on the screen yet */
void video_seen(int on);                               /* the film's place is on the screen now, or not */
/* the picture that belongs on the screen now: planes of w x h bytes and w/2 x h/2 pairs; 0: none. Drawing thread only; valid until the next call */
const u8 *video_take(const u8 **uv, int *w, int *h, int *fresh);

/* ---- screen.c ---- */
int screen_start(void);
void screen_place(int x, int y, int w, int h);         /* w 0: no picture */
void screen_draw(void);

/* ---- sound.c, car.c, dim.c ---- */
void sound_start(void);
extern volatile int sound_ours;
void car_start(void);
void dim_start(void);
#ifdef __cplusplus
}
#endif
