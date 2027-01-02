/* app.h - what the files of the core share. The core is plain C; it runs on threads of the app's one program, and the screens talk to it
 * over 127.0.0.1 (api.c). The same core is also built as a program for a computer, for the tests and the preview. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include "util/util.h"
#include "net/net.h"

#define APP_ID "0x0000005C"
#define APP_LOG "SensusIptvPlayer"                     /* its folder in the log folder all apps share */
#define API_PORT 47310

extern char g_app[300], g_data[300];                  /* the app's folder and the one for its data, without a \ at the end */
void core_prepare(const char *root, const char *app_dir);      /* folders and log; core_start does it if it has not been done */
int core_start(const char *root, const char *app_dir);
void out_start(const char *dump, int speed);          /* pc_out.c: something that listens and looks where there is no unit */
int out_show(u16 port, int silent);                   /* the same for tools/preview.py: pictures to the window that listens at this port */
int api_serve(u16 port);                              /* does not come back */
void api_thread(void *port);

/* ---- settings (store.c) ---- */
typedef struct {
  int quality;                                        /* of channels that offer several: 0 up to 576 lines, 1 the smallest, 2 up to 1080 lines */
  int display;                                        /* 1: what plays is shown on the driver display */
  int zoom;                                           /* of the picture in full screen: 0 all of it, 1 larger, 2 as high as the screen */
  int stands;                                         /* 1: pictures only while the car stands */
  int decoder;                                        /* of pictures: 0 the app's own, the car's for large pictures and when that is too slow, 1 only the app's, 2 the car's */
} settings;
extern settings g_set;
void settings_load(void);
const char *settings_put(const char *key, const char *value);
/* a file of lines "key value" in the data folder */
char *store_read(const char *name);                   /* pl_free it; 0: there is none */
int store_get(const char *text, const char *key, char *out, u32 cap);     /* 1: found */
int store_write(const char *name, const st_buf *b);   /* the old file stays until the new one is whole. 0 ok */

/* ---- the channels (tv.c); each function gives 0, or why not ---- */
#define URL_MOST 1000
typedef struct { char n[120], g[80], url[URL_MOST]; } channel;
void tv_start(void);
void tv_json(st_buf *b);                              /* ,"phase":... : a part of the state for the screens */
const char *tv_groups(st_buf *b);
const char *tv_list(const char *group, const char *words, u32 start, u32 size, st_buf *b);
const char *tv_source(const char *url);               /* the address of the playlist; it is fetched now and at each start. "": none */
const char *tv_refresh(void);
const char *tv_usb(void);                             /* the first playlist on a USB stick */
const char *tv_report(void);                          /* the log onto a USB stick */
const char *tv_favourite(u32 k, u32 serial, int on);
/* The channels of a list around number k into `to`, at most `most`. *at: where k is. How many; 0 with *e */
int tv_queue(u32 k, u32 serial, const char *group, const char *words, channel *to, int most, int *at, const char **e);

/* ---- playing (player.c) ---- */
void player_start(void);
void player_json(st_buf *b);
const char *player_play(u32 k, u32 serial, const char *group, const char *words);
const char *player_act(const char *what);             /* toggle pause resume next prev stop again dare */
const char *player_stream(int audio);                 /* which of the channel's sounds */

/* from the unit's side (view/), or pc_out.c on a computer */
enum { PIC_OK, PIC_NONE, PIC_BAD, PIC_HELD };         /* pictures: can be shown; this unit has no decoder we can use; it failed; it is left alone after a bad end */
void player_pictures(int state);
void player_parked(int parked);                       /* 1: the car lets the driver use everything, 0: it does not. It speaks only when that changes: until then it counts as standing */
const char *player_passenger(u32 drive);             /* someone tapped "I'm not the driver" during that drive (see player_json): pictures while driving too, for this drive */
#ifndef ST_IHU
void player_stood_long(void);                         /* tests: the car has stood long enough to ask again */
#endif
void player_sound(int ours);                          /* 1: the car's sound is ours, 0: another source has it, -1: it was asked for and not given */
int player_wants_sound(void);                         /* the sound thread should have it and play */
void player_slow(void);                               /* the unit cannot decode the pictures fast enough */
int player_dared(void);                               /* 1 and clears: the user wants the decoder to be tried again */
typedef struct { int kind; char title[160], group[160]; } player_now;     /* kind 0: nothing */
void player_showing(player_now *n);                   /* for the driver display and the tile */
int player_picture_on(void);                          /* 1: a picture belongs on the screen now */
int player_is_parked(void);                           /* 1: pictures may be shown: the car stands, the settings do not ask, or a passenger said so */
int player_is_film(void);                             /* 1: a channel is open */
#ifdef __cplusplus
}
#endif
