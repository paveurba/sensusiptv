/* store.c - the app's own small files, and the settings */
#include "app.h"
#include "platform/platform.h"

settings g_set = { .next = 1, .display = 1, .subs = 100 };

char *store_read(const char *name)
{
  char p[340];
  st_fmt(p, sizeof p, "%s\\%s", g_data, name);
  return pl_read_all(p, 0, 1u << 16);
}

int store_get(const char *t, const char *key, char *out, u32 cap)
{
  u32 k = st_len(key), n = 0;
  out[0] = 0;
  while (t && *t) {
    if (st_starts(t, key) && t[k] == ' ') {
      for (t += k + 1; *t && *t != '\n' && *t != '\r' && n + 1 < cap; ) out[n++] = *t++;
      out[n] = 0;
      return 1;
    }
    while (*t && *t != '\n') t++;
    if (*t) t++;
  }
  return 0;
}

int store_write(const char *name, const st_buf *b)
{
  char p[340], t[345];
  st_fmt(p, sizeof p, "%s\\%s", g_data, name);
  st_fmt(t, sizeof t, "%s.new", p);
  if (b->failed || pl_write_all(t, b->p ? b->p : "", b->len)) { pl_log("%s cannot be written", name); return -1; }
  pl_delete(p);
  return pl_rename(t, p);
}

static const struct { const char *key; int *at, most; } ALL[] = { { "quality", &g_set.quality, 3 }, { "next", &g_set.next, 1 }, { "display", &g_set.display, 1 }, { "subs", &g_set.subs, 200 }, { "decoder", &g_set.decoder, 2 }, { "stands", &g_set.stands, 1 } };
#define COUNT (sizeof ALL / sizeof *ALL)

void settings_load(void)
{
  char *t = store_read("settings.txt"), v[20];
  u32 i, n;
  for (i = 0; i < COUNT; i++) if (store_get(t, ALL[i].key, v, sizeof v) && st_parse_u32(v, &n) && (int)n <= ALL[i].most) *ALL[i].at = (int)n;
  if (g_set.subs < 50) g_set.subs = 100;
  pl_free(t);
}

const char *settings_put(const char *key, const char *value)
{
  st_buf b;
  u32 i, n;
  for (i = 0; i < COUNT && !st_eq(ALL[i].key, key); i++) {}
  if (i == COUNT || !st_parse_u32(value, &n) || (int)n > ALL[i].most) return "There is no such setting.";
  *ALL[i].at = (int)n;
  sb_init(&b);
  for (i = 0; i < COUNT; i++) sb_fmt(&b, "%s %d\n", ALL[i].key, *ALL[i].at);
  store_write("settings.txt", &b);
  sb_free(&b);
  return 0;
}
