/* platform.h - what the service needs of the system it runs on */
#pragma once
#include "util/util.h"

/* Paths are UTF-8 with backslashes, as on the unit ("\\HDD3\\Qt\\..."). On a PC
 * the platform layer puts them under the --root folder. */
void pl_init(const char *root);
void *pl_alloc(u32 n);                                /* zeroed; NULL on failure */
void pl_free(void *p);
u32 pl_ticks(void);
void pl_sleep(u32 ms);
int pl_log_open(const char *path);                    /* 0 ok, -1: another process has it */
void pl_log_share(const char *app, const char *program);   /* from here on also to the folder all apps share (ihu/applog.h) */
void pl_log(const char *fmt, ...);
void pl_now(u32 *days, u32 *seconds);                 /* days since 1 Jan year 0, seconds in the day (UTC) */
u32 pl_unix(void);                                    /* seconds since 1970, UTC */
void pl_random(u8 *buf, u32 n);

typedef void *pl_file;
pl_file pl_open(const char *path, int write);         /* write: create or truncate */
int pl_read(pl_file f, void *buf, u32 n);             /* bytes read, -1 on error */
int pl_write(pl_file f, const void *buf, u32 n);      /* 0 ok, -1 error */
int pl_seek(pl_file f, u32 pos);
u32 pl_size(pl_file f);
void pl_close(pl_file f);
int pl_exists(const char *path);
int pl_isdir(const char *path);
int pl_mkdirs(const char *path);
int pl_delete(const char *path);
int pl_rmtree(const char *path);
int pl_rename(const char *from, const char *to);
int pl_copy(const char *from, const char *to);
void *pl_read_all(const char *path, u32 *size, u32 max); /* terminated with a 0 byte */
int pl_write_all(const char *path, const void *data, u32 n);
typedef void (*pl_list_fn)(void *ctx, const char *name, int isdir);
int pl_list(const char *dir, pl_list_fn fn, void *ctx);

int pl_net_init(void);
int pl_connect(const char *host, u16 port, u32 timeout_ms, int (*stopped)(void *), void *ctx, int *code, char *why, u32 whycap);   /* socket, or -1 with the system's error in *code; the timeout is for the name and
                                                       * for each address, all addresses together get twice that */
int pl_allow_port(u16 port);                          /* the firewall lets our connections to this port out, as long as the program runs; 0 ok */
int pl_listen_loopback(u16 port);
int pl_accept(int ls, u32 timeout_ms);                /* socket, -1 error, -2 timeout */
u32  pl_ready(const int *socks, int n, u32 timeout_ms);              /* which of up to 32 have something to read: bit i for socks[i] */
int pl_send(int s, const void *buf, u32 n);           /* 0 ok, -1 error */
int pl_recv(int s, void *buf, u32 n, u32 timeout_ms); /* bytes, 0 closed, -1 error, -2 timeout */
void pl_closesock(int s);
int pl_thread(void (*fn)(void *), void *arg);
int pl_thread_at(void (*fn)(void *), void *arg, int priority);     /* 251 is normal on the unit, smaller more urgent; no matter on a PC */
typedef void *pl_mutex;                               /* may be taken again by the thread that has it */
pl_mutex pl_mutex_new(void);
void pl_take(pl_mutex m);
void pl_give(pl_mutex m);
void pl_lock(void);                                   /* one mutex for whatever is short and rare */
void pl_unlock(void);
