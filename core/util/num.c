/* num.c - numbers and dates as text. No 64-bit division and no maths library: neither is there on the unit. */
#include "util/util.h"

int st_isdigit(char c) { return c >= '0' && c <= '9'; }

int st_hexval(char c)
{
  if (c >= '0' && c <= '9') return c - '0';
  c = st_lower(c);
  return c >= 'a' && c <= 'f' ? c - 'a' + 10 : -1;
}

int st_real(char *out, u32 cap, double v, int decimals)
{
  static const double P[7] = { 1, 10, 100, 1000, 10000, 100000, 1000000 };
  u32 whole, frac;
  int neg = v < 0, i, n;
  char f[8];
  if (decimals < 0) decimals = 0;
  if (decimals > 6) decimals = 6;
  if (v != v) { st_copy(out, cap, "nan"); return 3; }
  if (neg) v = -v;
  v += 0.5 / P[decimals];
  if (v >= 4294967295.0) { st_copy(out, cap, neg ? "-4294967295" : "4294967295"); return neg ? 11 : 10; }
  whole = (u32)v;
  frac = (u32)((v - (double)whole) * P[decimals]);
  if (!whole && !frac) neg = 0;                        /* no "-0.0" */
  for (i = decimals - 1; i >= 0; i--) { f[i] = (char)('0' + frac % 10u); frac /= 10u; }
  f[decimals] = 0;
  n = st_fmt(out, cap, "%s%u%s%s", neg ? "-" : "", whole, decimals ? "." : "", f);
  return n;
}

double st_atof(const char *s)
{
  double v = 0, scale = 1;
  int neg = 0;
  while (*s == ' ') s++;
  if (*s == '-') { neg = 1; s++; } else if (*s == '+') s++;
  for (; st_isdigit(*s); s++) v = v * 10 + (*s - '0');
  if (*s == '.') for (s++; st_isdigit(*s); s++) { scale /= 10; v += scale * (*s - '0'); }
  return neg ? -v : v;
}

void sb_real(st_buf *b, double v, int decimals)
{
  char t[40];
  st_real(t, sizeof t, v, decimals);
  sb_str(b, t);
}

double js_real(js_node *obj, const char *key, double dflt)
{
  js_node *n = js_get(obj, key);
  return n && n->type == JS_NUM ? st_atof(n->str) : dflt;
}

int js_bool(js_node *obj, const char *key, int dflt)
{
  js_node *n = js_get(obj, key);
  return n && n->type == JS_BOOL ? (int)n->num : dflt;
}

/* civil date from days since 1970 (H. Hinnant's algorithm) */
void st_time(char *out, u32 cap, u32 t, int style)
{
  u32 days = t / 86400u, s = t % 86400u, z = days + 719468u, era = z / 146097u, doe = z - era * 146097u;
  u32 yoe = (doe - doe / 1460u + doe / 36524u - doe / 146096u) / 365u, doy = doe - (365u * yoe + yoe / 4u - yoe / 100u);
  u32 mp = (5u * doy + 2u) / 153u, d = doy - (153u * mp + 2u) / 5u + 1u, m = mp < 10u ? mp + 3u : mp - 9u, y = yoe + era * 400u + (m <= 2u);
  if (style == 1) st_fmt(out, cap, "%04u-%02u-%02u %02u:%02u", y, m, d, s / 3600u, s / 60u % 60u);
  else if (style == 2) st_fmt(out, cap, "%04u-%02u-%02u_%02u%02u%02u", y, m, d, s / 3600u, s / 60u % 60u, s % 60u);
  else st_fmt(out, cap, "%04u-%02u-%02uT%02u:%02u:%02uZ", y, m, d, s / 3600u, s / 60u % 60u, s % 60u);
}
