/* system.c - start-up, memory, threads, the log, the clock and randomness. */
#if defined(ST_IHU) || defined(_WIN32)              /* elsewhere: posix.c */
#include "util/util.h"
#include "platform/platform.h"
#include "platform/win.h"
#include "../../ihu/applog.h"
#ifdef ST_IHU
#include "../../ihu/thread.h"
#endif

static wchar_t g_root[MAX_PATH];
static HANDLE g_log = INVALID_HANDLE_VALUE;
static HANDLE g_mutex;
static HANDLE g_logmutex;

/* device path (UTF-8) -> wide path, under the root folder when testing on a PC */
int wpath(const char *p, wchar_t *out, u32 cap)
{
  u32 n = 0;
  int m;
  while (g_root[n]) { if (n + 1 >= cap) return 0; out[n] = g_root[n]; n++; }
  m = MultiByteToWideChar(CP_UTF8, 0, p, -1, out + n, (int)(cap - n));
  if (m <= 0) { out[0] = 0; return 0; }
  return 1;
}

void pl_init(const char *root)
{
  g_root[0] = 0;
  if (root && *root) MultiByteToWideChar(CP_UTF8, 0, root, -1, g_root, MAX_PATH - 1);
  g_mutex = CreateMutexW(0, FALSE, 0);
  g_logmutex = CreateMutexW(0, FALSE, 0);
}

void *pl_alloc(u32 n) { return LocalAlloc(LMEM_ZEROINIT, n ? n : 1); }
void pl_free(void *p) { if (p) LocalFree(p); }
u32 pl_ticks(void) { return GetTickCount(); }
void pl_sleep(u32 ms) { Sleep(ms); }
void pl_lock(void) { WaitForSingleObject(g_mutex, INFINITE); }
void pl_unlock(void) { ReleaseMutex(g_mutex); }

pl_mutex pl_mutex_new(void) { return CreateMutexW(0, FALSE, 0); }
void pl_take(pl_mutex m) { WaitForSingleObject(m, INFINITE); }
void pl_give(pl_mutex m) { ReleaseMutex(m); }

/* ---- threads ------------------------------------------------------------------ */

typedef struct { void (*fn)(void *); void *arg; } thread_start;

static DWORD ST_THREADCALL thread_tramp(void *p)
{
  thread_start t = *(thread_start *)p;
  pl_free(p);
  t.fn(t.arg);
  return 0;
}

int pl_thread(void (*fn)(void *), void *arg) { return pl_thread_at(fn, arg, 251); }
int pl_thread_at(void (*fn)(void *), void *arg, int priority)
{
  thread_start *t = pl_alloc(sizeof *t);
  DWORD tid;
  HANDLE h;
  if (!t) return -1;
  t->fn = fn; t->arg = arg;
#ifdef ST_IHU
  h = ihu_thread(0, thread_tramp, t, 0, &tid);
#else
  h = CreateThread(0, 0, thread_tramp, t, 0, &tid);
#endif
  if (!h) { pl_free(t); return -1; }
#ifdef ST_IHU
  if (priority != 251) {
    static int (*set)(HANDLE, int);
    HANDLE m = set ? 0 : LoadLibraryW(L"coredll.dll");
    if (m) set = (int (*)(HANDLE, int))GetProcAddressW(m, L"CeSetThreadPriority");
    if (set) set(h, priority);
  }
#else
  (void)priority;
#endif
  CloseHandle(h);
  return 0;
}

/* ---- log -------------------------------------------------------------------- */

int pl_log_open(const char *path)
{
  wchar_t w[MAX_PATH * 2];
  if (!wpath(path, w, MAX_PATH * 2)) return -1;
  g_log = CreateFileW(w, GENERIC_WRITE, FILE_SHARE_READ, 0, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
  if (g_log == INVALID_HANDLE_VALUE) return -1;
  if (GetFileSize(g_log, 0) > 256u * 1024u) {      /* start again rather than grow without end */
    CloseHandle(g_log);
    g_log = CreateFileW(w, GENERIC_WRITE, FILE_SHARE_READ, 0, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, 0);
    if (g_log == INVALID_HANDLE_VALUE) return -1;
  }
  SetFilePointer(g_log, 0, 0, FILE_END);
  return 0;
}

void pl_log_share(const char *app, const char *program)
{
  wchar_t drive[MAX_PATH * 2], a[40], p[40];
  if (!wpath("\\HDD3", drive, MAX_PATH * 2)) return;
  if (MultiByteToWideChar(CP_UTF8, 0, app, -1, a, 40) <= 0 || MultiByteToWideChar(CP_UTF8, 0, program, -1, p, 40) <= 0) return;
  applog_start(drive, a, p);
}

void pl_log(const char *fmt, ...)
{
  char line[600];
  wchar_t wl[600];
  DWORD put;
  int n, i;
  __builtin_va_list ap;
  n = st_fmt(line, 16, "[%u] ", pl_ticks() / 1000u);
  __builtin_va_start(ap, fmt);
  n += st_vfmt(line + n, (u32)(sizeof line - 3 - (u32)n), fmt, ap);
  __builtin_va_end(ap);
  if (n > (int)sizeof line - 3) n = (int)sizeof line - 3;
  line[n++] = '\r'; line[n++] = '\n'; line[n] = 0;
  for (i = 0; i <= n; i++) wl[i] = (u8)line[i] < 128 ? (wchar_t)line[i] : L'?';
  WaitForSingleObject(g_logmutex, INFINITE);
  OutputDebugStringW(wl);
#ifndef ST_IHU
  WriteFile(GetStdHandle(STD_OUTPUT_HANDLE), line, (DWORD)n, &put, 0);
#endif
  if (g_log != INVALID_HANDLE_VALUE) { WriteFile(g_log, line, (DWORD)n, &put, 0); FlushFileBuffers(g_log); }
  applog_write(line, (unsigned)n);
  ReleaseMutex(g_logmutex);
}

/* ---- time and randomness ------------------------------------------------------ */

void pl_now(u32 *days, u32 *seconds)
{
  SYSTEMTIME t;
  int y, m, era;
  u32 yoe, doy, doe;
  memset(&t, 0, sizeof t);
  GetSystemTime((void *)&t);
  /* days from civil (H. Hinnant), then shifted to "days since 1 January, year 0" */
  y = t.wYear; m = t.wMonth;
  if (m <= 2) y--;
  era = y / 400;
  yoe = (u32)(y - era * 400);
  doy = (153u * (u32)(m > 2 ? m - 3 : m + 9) + 2u) / 5u + t.wDay - 1u;
  doe = yoe * 365u + yoe / 4u - yoe / 100u + doy;
  *days = (u32)era * 146097u + doe + 60u;   /* +60: 1 Mar year 0 is day 60 of year 0 */
  *seconds = t.wHour * 3600u + t.wMinute * 60u + t.wSecond;
}

u32 pl_unix(void)
{
  u32 days, secs;
  pl_now(&days, &secs);
  return (days - 719528u) * 86400u + secs;      /* 1 January 1970 is day 719528 */
}

void pl_random(u8 *buf, u32 n)
{
  static u32 mix = 0x9E3779B9u;
  u32 i;
  memset(buf, 0, n);
  {
#ifdef ST_IHU
    typedef BOOL (*genfn)(DWORD, BYTE *);
    HANDLE m = LoadLibraryW(L"coredll.dll");
    genfn fn = m ? (genfn)GetProcAddressW(m, L"CeGenRandom") : 0;
    if (fn) fn(n, buf);
#else
    typedef BOOLEAN (WINAPI *genfn)(void *, ULONG);
    HMODULE m = LoadLibraryW(L"advapi32.dll");
    genfn fn = m ? (genfn)(void *)GetProcAddress(m, "SystemFunction036") : 0;
    if (fn) fn(buf, n);
#endif
  }
  /* stir in the clock and addresses as well, in case the system source is missing */
  for (i = 0; i < n; i++) {
    mix ^= GetTickCount() + (u32)(size_t)&i + i;
    mix ^= mix << 13; mix ^= mix >> 17; mix ^= mix << 5;
    buf[i] ^= (u8)(mix >> 11);
  }
}
#endif
