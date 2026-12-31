/* app.h - what the files of the core share. The core is plain C; it runs on threads of the app's one program, and the screens talk to it
 * over 127.0.0.1 (api.c). The same core is also built as a program for a PC, for the tests and the preview. */
#pragma once
#ifdef __cplusplus
extern "C" {
#endif
#include "util/util.h"
#include "net/net.h"

#define APP_ID "0x0000005A"
#define APP_LOG "SensusPlex"                           /* its folder in the log folder all apps share */
#define API_PORT 47200

extern char g_app[300], g_data[300];                  /* the app's folder and the one for its data, without a \ at the end */
void core_prepare(const char *root, const char *app_dir);      /* folders and log; core_start does it if it has not been done */
int core_start(const char *root, const char *app_dir, const char *plex_tv);      /* 0: another one runs already (PC). plex_tv: a stand-in for it, tests only */
void out_start(const char *dump, int speed);          /* pc_out.c: something that listens and looks where there is no unit */
int out_show(u16 port, int silent);                              /* the same for tools/preview.py: sound from the PC, pictures to the window that listens at this port */
int api_serve(u16 port);                              /* does not come back */
void api_thread(void *port);

/* ---- settings (store.c) ---- */
typedef struct {
  int quality;                                        /* 0 automatic, 1 little data, 2 standard, 3 high */
  int next;                                           /* 1: the next episode by itself */
  int display;                                        /* 1: what plays is shown on the driver display */
  int subs;                                           /* the size of subtitles in percent */
  int stands;                                         /* 1: pictures only while the car stands */
  int decoder;                                        /* of pictures: 0 the app's own, and the car's when that is too slow, 1 only the app's, 2 the car's */
} settings;
extern settings g_set;
void settings_load(void);
const char *settings_put(const char *key, const char *value);
/* a file of lines "key value" in the data folder */
char *store_read(const char *name);                   /* pl_free it; 0: there is none */
int store_get(const char *text, const char *key, char *out, u32 cap);     /* 1: found */
int store_write(const char *name, const st_buf *b);   /* the old file stays until the new one is whole. 0 ok */

/* ---- the account and its servers (plex.c) ---- */
void plex_start(const char *plex_tv);
void plex_json(st_buf *b);                            /* ,"phase":... : a part of the state for the screens */
const char *plex_signin(int on);
const char *plex_signout(void);
const char *plex_server(const char *id);
const char *plex_user(const char *uuid, const char *pin);
const char *plex_refresh(void);                       /* asks plex.tv again */
/* A connection to the server in use. head gets the lines each request to it needs, the token among them. 0 ok; -1: there is no server */
int pm_to(hc *c, char *head, u32 cap);
/* A request to it. b: gets the answer, or 0 where only the status counts. Gives the status, or 0 with c->err */
u32 pm_ask(hc *c, const char *method, const char *path, const char *more, st_buf *b, u32 most);
void pm_lost(void);                                   /* no connection could be made: another way is looked for */
u32 pm_serial(void);                                  /* changes with the server, user and connection */
const char *pm_why(const hc *c, u32 status);          /* for the screen */
extern char g_ident[400];                             /* the lines every request of ours has */
void sb_url(st_buf *b, const char *s);                /* percent-encoded */

/* ---- what there is to see (library.c); each gives 0, or why not ---- */
const char *lib_home(hc *c, st_buf *out);
const char *lib_list(hc *c, const char *path, u32 start, u32 size, st_buf *out);
const char *lib_item(hc *c, const char *id, st_buf *out);
const char *lib_search(hc *c, const char *words, st_buf *out);
const char *lib_cover(hc *c, const char *path, int w, int h, st_buf *out);       /* a PNG */
const char *lib_watched(hc *c, const char *id, int on);
void lib_forget(void);                                /* the pictures that are kept */

/* ---- playing (player.c) ---- */
void player_start(void);
void player_json(st_buf *b);
void player_queue_json(st_buf *b);
/* list: where the titles around it come from, a path of the server, or "" for this one alone; ms: where to begin, -1: where it was left */
const char *player_play(const char *id, const char *list, int ms, int shuffle);
const char *player_act(const char *what);             /* toggle pause resume next prev stop again dare */
const char *player_jump(int n);                       /* the title n of the queue */
const char *player_seek(u32 ms);
const char *player_stream(int audio, int subtitle);   /* ids; -1: as it is; subtitle 0: none */
const char *player_repeat(int how);                   /* 0 no, 1 all, 2 one */
void player_leave(u32 ms);                            /* the app closes: tells the server, waits that long at most */

/* from the unit's side (view/), or pc_out.c on a PC */
enum { PIC_OK, PIC_NONE, PIC_BAD, PIC_HELD };         /* pictures: can be shown; this unit has no decoder we can use; it failed; it is left alone after a bad end */
void player_pictures(int state);
void player_parked(int parked);                       /* 1: the car lets the driver use everything, 0: it does not. It speaks only when that changes: until then it counts as standing, as in Android Auto+ */
void player_sound(int ours);                          /* 1: the car's sound is ours, 0: another source has it, -1: it was asked for and not given */
int player_wants_sound(void);                         /* the sound thread should have it and play */
void player_slow(void);                               /* the unit cannot decode the pictures fast enough: smaller ones, if the quality is automatic */
int player_dared(void);                               /* 1 and clears: the user wants the decoder to be tried again */
typedef struct { int kind; char title[160], artist[160], album[160]; char cover[200]; } player_now;     /* kind 0: nothing; cover: a path of the server */
void player_showing(player_now *n);                   /* for the driver display and the tile */
int player_picture_on(void);                          /* 1: a picture belongs on the screen now */
int player_is_parked(void);                           /* 1: pictures may be shown: the car stands, or the settings do not ask */
int player_is_film(void);                             /* 1: a film or an episode is open */
#ifdef __cplusplus
}
#endif
