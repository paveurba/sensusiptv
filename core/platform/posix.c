/* posix.c - the platform layer on a Mac (or Linux), for the tests and the preview: what system.c, files.c, sockets.c and unit_pc.c do elsewhere. */
#if !defined(ST_IHU) && !defined(_WIN32)
#define _DARWIN_C_SOURCE
#define _DEFAULT_SOURCE
#include <arpa/inet.h>
#include <dirent.h>
#include <errno.h>
#include <fcntl.h>
#include <netdb.h>
#include <netinet/in.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/socket.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>
#include "platform/platform.h"

static char root_[600];
static pthread_mutex_t *all_, *log_lock;
static FILE *log_;

static int real(const char *p, char *out, size_t cap)
{
  int n = snprintf(out, cap, "%s%s", root_, p);
  if (n < 0 || (size_t)n >= cap) return 0;
  for (char *c = out + strlen(root_); *c; c++) if (*c == '\\') *c = '/';
  return 1;
}

pl_mutex pl_mutex_new(void)
{
  pthread_mutex_t *m = malloc(sizeof *m);
  pthread_mutexattr_t a;
  pthread_mutexattr_init(&a); pthread_mutexattr_settype(&a, PTHREAD_MUTEX_RECURSIVE);
  pthread_mutex_init(m, &a);
  return m;
}
void pl_take(pl_mutex m) { pthread_mutex_lock(m); }
void pl_give(pl_mutex m) { pthread_mutex_unlock(m); }
void pl_lock(void) { pl_take(all_); }
void pl_unlock(void) { pl_give(all_); }

void pl_init(const char *root)
{
  snprintf(root_, sizeof root_, "%s", root ? root : "");
  all_ = pl_mutex_new(); log_lock = pl_mutex_new();
  signal(SIGPIPE, SIG_IGN);
}
void *pl_alloc(u32 n) { return calloc(1, n ? n : 1); }
void pl_free(void *p) { free(p); }
u32 pl_ticks(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return (u32)((u64)t.tv_sec * 1000u + (u64)t.tv_nsec / 1000000u); }
void pl_sleep(u32 ms) { usleep(ms * 1000u); }

typedef struct { void (*fn)(void *); void *arg; } start;
static void *tramp(void *p) { start s = *(start *)p; free(p); s.fn(s.arg); return 0; }
int pl_thread(void (*fn)(void *), void *arg)
{
  pthread_t t;
  start *s = malloc(sizeof *s);
  s->fn = fn; s->arg = arg;
  if (pthread_create(&t, 0, tramp, s)) { free(s); return -1; }
  pthread_detach(t);
  return 0;
}
int pl_thread_at(void (*fn)(void *), void *arg, int priority) { (void)priority; return pl_thread(fn, arg); }

int pl_log_open(const char *path) { char p[900]; if (!real(path, p, sizeof p)) return -1; log_ = fopen(p, "a"); return log_ ? 0 : -1; }
void pl_log_share(const char *app, const char *program) { (void)app; (void)program; }
void pl_log(const char *fmt, ...)
{
  char line[600];
  __builtin_va_list ap;
  __builtin_va_start(ap, fmt);
  st_vfmt(line, sizeof line, fmt, ap);
  __builtin_va_end(ap);
  pl_take(log_lock);
  if (log_) { fprintf(log_, "[%u] %s\n", pl_ticks() / 1000u, line); fflush(log_); }
  pl_give(log_lock);
}
u32 pl_unix(void) { return (u32)time(0); }
void pl_now(u32 *days, u32 *seconds) { u32 t = pl_unix(); *days = t / 86400u + 719528u; *seconds = t % 86400u; }
void pl_random(u8 *b, u32 n) { int f = open("/dev/urandom", O_RDONLY); if (f < 0 || read(f, b, n) != (ssize_t)n) abort(); close(f); }

/* ---- files ---- */
pl_file pl_open(const char *path, int write) 
{
  char p[900];
  FILE *f = real(path, p, sizeof p) ? fopen(p, write ? "wb" : "rb") : 0;
  if (f && write) setvbuf(f, 0, _IONBF, 0);            /* written at once, as on Windows */
  return f;
}
int pl_read(pl_file f, void *b, u32 n) { size_t r = fread(b, 1, n, f); return ferror((FILE *)f) ? -1 : (int)r; }
int pl_write(pl_file f, const void *b, u32 n) { return fwrite(b, 1, n, f) == n ? 0 : -1; }
int pl_seek(pl_file f, u32 pos) { return fseek(f, (long)pos, SEEK_SET); }
u32 pl_size(pl_file f) { struct stat s; return fstat(fileno((FILE *)f), &s) ? 0xFFFFFFFFu : (u32)s.st_size; }
void pl_close(pl_file f) { if (f) fclose(f); }
static int look(const char *path, struct stat *s) { char p[900]; return real(path, p, sizeof p) && !stat(p, s); }
int pl_exists(const char *path) { struct stat s; return look(path, &s); }
int pl_isdir(const char *path) { struct stat s; return look(path, &s) && S_ISDIR(s.st_mode); }
int pl_mkdirs(const char *path)
{
  char p[900];
  if (!real(path, p, sizeof p)) return -1;
  for (char *c = p + 1; *c; c++) if (*c == '/') { *c = 0; mkdir(p, 0755); *c = '/'; }
  mkdir(p, 0755);
  return pl_isdir(path) ? 0 : -1;
}
int pl_delete(const char *path) { char p[900]; return real(path, p, sizeof p) ? unlink(p) : -1; }
int pl_rename(const char *a, const char *b) { char p[900], q[900]; return real(a, p, sizeof p) && real(b, q, sizeof q) ? rename(p, q) : -1; }
int pl_list(const char *dir, pl_list_fn fn, void *ctx)
{
  char p[900], full[900];
  DIR *d;
  struct dirent *e;
  if (!real(dir, p, sizeof p) || !(d = opendir(p))) return -1;
  while ((e = readdir(d))) {
    struct stat s;
    if (!strcmp(e->d_name, ".") || !strcmp(e->d_name, "..")) continue;
    snprintf(full, sizeof full, "%s/%s", p, e->d_name);
    fn(ctx, e->d_name, !stat(full, &s) && S_ISDIR(s.st_mode));
  }
  closedir(d);
  return 0;
}
void *pl_read_all(const char *path, u32 *size, u32 max)
{
  pl_file f = pl_open(path, 0);
  u32 n;
  u8 *b;
  if (!f) return 0;
  n = pl_size(f);
  b = n > max ? 0 : pl_alloc(n + 2);
  if (b && pl_read(f, b, n) != (int)n) { pl_free(b); b = 0; }
  pl_close(f);
  if (b && size) *size = n;
  return b;
}
int pl_write_all(const char *path, const void *data, u32 n)
{
  char tmp[400];
  pl_file f;
  int rc;
  st_fmt(tmp, sizeof tmp, "%s.tmp", path);
  if (!(f = pl_open(tmp, 1))) return -1;
  rc = pl_write(f, data, n);
  pl_close(f);
  return rc ? -1 : pl_rename(tmp, path);
}

/* ---- sockets ---- */
int pl_net_init(void) { return 0; }
int pl_allow_port(u16 port) { (void)port; return 0; }
static int wait_(int s, short what, u32 ms) { struct pollfd p = { s, what, 0 }; int r = poll(&p, 1, (int)ms); return r > 0 ? 0 : r ? -1 : -2; }
int pl_connect(const char *host, u16 port, u32 ms, int (*stopped)(void *), void *ctx, int *code, char *why, u32 whycap)
{
  struct addrinfo want, *all, *a;
  char no[8];
  memset(&want, 0, sizeof want); want.ai_family = AF_INET; want.ai_socktype = SOCK_STREAM;
  snprintf(no, sizeof no, "%u", port);
  *code = 11001;
  if (getaddrinfo(host, no, &want, &all)) { st_copy(why, whycap, "name lookup: name not found"); return -1; }
  for (a = all; a; a = a->ai_next) {
    int s = socket(AF_INET, SOCK_STREAM, 0), f = fcntl(s, F_GETFL), e = 0;
    socklen_t n = sizeof e;
    u32 t = pl_ticks();
    fcntl(s, F_SETFL, f | O_NONBLOCK);
    if (connect(s, a->ai_addr, a->ai_addrlen) && errno != EINPROGRESS) e = errno;
    else {
      int r;
      do r = wait_(s, POLLOUT, 100); while (r == -2 && pl_ticks() - t < ms && !(stopped && stopped(ctx)));
      if (r) e = ETIMEDOUT; else getsockopt(s, SOL_SOCKET, SO_ERROR, &e, &n);
    }
    if (!e) { fcntl(s, F_SETFL, f); freeaddrinfo(all); return s; }
    close(s);
    *code = e;
    st_fmt(why, whycap, "connection: %s", e == ECONNREFUSED ? "refused by the server" : e == ETIMEDOUT ? "no answer" : "failed");
  }
  freeaddrinfo(all);
  return -1;
}
int pl_listen_loopback(u16 port)
{
  struct sockaddr_in a;
  int s = socket(AF_INET, SOCK_STREAM, 0), on = 1;
  memset(&a, 0, sizeof a); a.sin_family = AF_INET; a.sin_port = htons(port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
  setsockopt(s, SOL_SOCKET, SO_REUSEADDR, &on, sizeof on);
  if (bind(s, (void *)&a, sizeof a) || listen(s, 8)) { close(s); return -1; }
  return s;
}
u32 pl_ready(const int *socks, int n, u32 ms)
{
  struct pollfd p[32];
  u32 out = 0;
  int i;
  for (i = 0; i < n && i < 32; i++) { p[i].fd = socks[i]; p[i].events = POLLIN; p[i].revents = 0; }
  if (poll(p, (nfds_t)i, (int)ms) <= 0) return 0;
  while (i--) if (p[i].revents) out |= 1u << i;
  return out;
}
int pl_accept(int ls, u32 ms) { int r = wait_(ls, POLLIN, ms); return r ? r : accept(ls, 0, 0); }
int pl_send(int s, const void *b, u32 n) { const char *p = b; while (n) { ssize_t r = send(s, p, n, 0); if (r <= 0) return -1; p += r; n -= (u32)r; } return 0; }
int pl_recv(int s, void *b, u32 n, u32 ms) { int r = wait_(s, POLLIN, ms); return r == -2 ? -2 : (int)recv(s, b, n, 0); }
void pl_closesock(int s) { close(s); }
#endif
