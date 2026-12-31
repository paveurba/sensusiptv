/* help.c - small things: functions of the unit's DLLs, and what is written down when the app crashes */
#include "unit.h"

void *(*copy_fast)(void *, const void *, size_t) = memcpy;

HANDLE dll_load(const char *name)
{
  wchar_t w[80];
  int i = 0;
  for (; name[i] && i < 79; i++) w[i] = (wchar_t)name[i];
  w[i] = 0;
  HANDLE h = LoadLibraryW(w);
  if (!h) LOG("[dll] %s cannot be loaded, error %u", name, GetLastError());
  return h;
}

void *dll_function(HANDLE dll, const char *name)
{
  wchar_t w[220];
  int i = 0;
  if (!dll) return 0;
  for (; name[i] && i < 219; i++) w[i] = (wchar_t)name[i];
  w[i] = 0;
  void *p = GetProcAddressW(dll, w);
  if (!p) LOG("[dll] there is no %s", name);
  return p;
}

void *qvi(const char *name)
{
  static HANDLE dll;                                   /* loaded twice at worst, which does no harm */
  if (!dll) dll = dll_load("QtVictoriaIF.dll");
  return dll_function(dll, name);
}

__attribute__((noinline)) void touch_stack(int pages)
{
  volatile char here[2048];
  here[0] = 0;
  if (pages > 0) touch_stack(pages - 1);
  here[1] = here[0];
}

/* ---- a crash. The addresses are counted from ihu_main, whose place is in the log ---- */
typedef struct { void *base, *first; u32 first_protect, size, state, protect, type; } vmem_info;
static DWORD (*vquery)(const void *, vmem_info *, DWORD);

static int fatal(const DWORD *r)
{
  if (r[1] & 0x66u) return 0;                          /* it is being unwound */
  if (r[0] == 0x80000002u) return 1;                   /* misaligned */
  if (r[0] == 0xC0000027u || r[0] == 0xC0000029u) return 0;
  return (r[0] & 0xF0000000u) == 0xC0000000u;
}

static int words_at(u32 sp)                            /* how many can be read there */
{
  vmem_info m;
  memset(&m, 0, sizeof m);
  if (!sp || (sp & 3) || !vquery || vquery((const void *)(size_t)sp, &m, sizeof m) < sizeof m) return 0;
  if (m.state != 0x1000u || (m.protect & 0x101u) || !(m.protect & 0xEEu)) return 0;
  u32 base = (u32)(size_t)m.base;
  if (sp < base || sp - base >= m.size) return 0;
  u32 n = (m.size - (sp - base)) / 4;
  return n > 24 ? 24 : (int)n;
}

static LONG on_crash(void **info)
{
  static volatile int inside, count;
  static char t[420];
  if (!info || !info[0] || !info[1]) return 0;
  const DWORD *r = info[0], *c = info[1];              /* EXCEPTION_RECORD; CONTEXT: flags, r0 to r12, sp, lr, pc, psr */
  if (!fatal(r) || __sync_lock_test_and_set(&inside, 1)) return 0;
  if (__sync_fetch_and_add(&count, 1) < 5) {
    int n = 0, words = words_at(c[14]);
    LOG("[crash] code %x at %x, address %x %x; ihu_main is at %x", r[0], r[3], r[4] ? r[5] : 0, r[4] > 1 ? r[6] : 0, (u32)(size_t)ihu_main);
    for (int i = 1; i <= 17; i++) n += st_fmt(t + n, (u32)(sizeof t - (u32)n), "%x ", c[i]);
    LOG("[crash] r0 to r12, sp, lr, pc, psr: %s", t);
    n = 0; t[0] = 0;
    for (int i = 0; i < words && ((c[14] + 4u * (u32)i) & 0xFFF || !i); i++) n += st_fmt(t + n, (u32)(sizeof t - (u32)n), "%x ", ((const DWORD *)(size_t)c[14])[i]);
    LOG("[crash] stack: %s", t);
  }
  __sync_lock_release(&inside);
  return 0;                                            /* the search for one who handles it goes on */
}

void crash_watch(void)
{
  HANDLE core = LoadLibraryW(L"coredll.dll");
  void *(*fast)(void *, const void *, size_t) = core ? GetProcAddressW(core, L"memcpy") : 0;
  void *(*handler)(DWORD, void *) = core ? GetProcAddressW(core, L"AddVectoredExceptionHandler") : 0;
  vquery = core ? GetProcAddressW(core, L"VirtualQuery") : 0;
  if (fast) copy_fast = fast;
  if (handler) handler(0, on_crash);
}
