/* main.c - the start of the core. In the car view/main.cpp calls core_start, as window and core are one program there. On a PC the core is
 * a program of its own, against a folder that stands in for the unit's drives:
 *   plexcore --root <folder> [--port N] [--plextv http://127.0.0.1:N] [--dump <folder>] [--speed N]
 * --plextv takes the place of plex.tv, for the tests; only then are servers without TLS allowed.
 * --dump keeps the sound and the pictures that would have gone to the unit; --speed plays N times as fast.
 * --show N: for tools/preview.py, the sound comes out of the PC and the pictures go to the window that listens at port N; --silent 1: without the sound. */
#include "app.h"
#include "platform/platform.h"
#include "media/flow.h"

char g_app[300], g_data[300];

void core_prepare(const char *root, const char *app_dir)
{
  char path[340];
  u32 i, last = 0;
  if (g_app[0]) return;
  pl_init(root);
  st_copy(g_app, sizeof g_app, app_dir);
  for (i = 0; app_dir[i]; i++) if (app_dir[i] == '\\') last = i;      /* ...\0x0000005A\app -> ...\0x0000005A\data */
  st_copy(g_data, last + 1 < sizeof g_data ? last + 1 : sizeof g_data, app_dir);
  st_cat(g_data, sizeof g_data, "\\data");
  pl_mkdirs(g_data);
  st_fmt(path, sizeof path, "%s\\plex.log", g_data);
  pl_log_open(path);
  pl_log_share(APP_LOG, "app");
  pl_log("Player for Plex (unofficial) " ST_VERSION " starting in %s", g_app);
}

int core_start(const char *root, const char *app_dir, const char *plex_tv)
{
  char path[340];
  int n;
  core_prepare(root, app_dir);
  st_fmt(path, sizeof path, "%s\\cacert.pem", g_app);
  n = http_load_roots(path);
  if (n > 0) pl_log("%d trusted certificate roots", n); else pl_log("no trusted certificate roots in %s", path);
  if (pl_net_init()) pl_log("no network");
  hc_plain(plex_tv != 0);
  settings_load();
  player_start();
  plex_start(plex_tv);
  return 1;
}

#ifndef ST_IHU
int main(int argc, char **argv)
{
  const char *root = 0, *tv = 0, *dump = 0;
  u32 port = API_PORT, speed = 1, show = 0, silent = 0;
  int i;
  for (i = 1; i + 1 < argc; i++) {
    if (st_eq(argv[i], "--root")) root = argv[++i];
    else if (st_eq(argv[i], "--plextv")) tv = argv[++i];
    else if (st_eq(argv[i], "--dump")) dump = argv[++i];
    else if (st_eq(argv[i], "--port")) st_parse_u32(argv[++i], &port);
    else if (st_eq(argv[i], "--speed")) st_parse_u32(argv[++i], &speed);
    else if (st_eq(argv[i], "--show")) st_parse_u32(argv[++i], &show);
    else if (st_eq(argv[i], "--silent")) st_parse_u32(argv[++i], &silent);
  }
  if (!root) return 2;
  core_start(root, "\\HDD3\\Qt\\" APP_ID "\\app", tv);
  if (!show || out_show((u16)show, (int)silent)) out_start(dump, (int)speed);
  return api_serve((u16)port) ? 1 : 0;
}
#endif
