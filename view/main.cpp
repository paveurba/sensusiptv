/* main.cpp - Player for Plex on the head unit, started by QtArbiter when the tile is opened.
 *
 * It registers with the unit under the ID on its command line (args.h), starts the core (core/, on threads of its own), shows qml\main.qml
 * with the unit's own Qt 5.1, and answers the HMI (shell.cpp). The start-up is Homebrew's (SPAppstore), which runs on a car. */
#include "view.h"
#include "args.h"
#include "net/permit.h"

void operator delete(void *) noexcept {}                 /* nothing here is ever freed */
void operator delete(void *, unsigned int) noexcept {}

wchar_t g_base[260];

static QString qs(const wchar_t *s) { return QString::fromWCharArray((const ushort_t *)s, (int)ihu_wcslen(s)); }
static void on_qt_message(QtMsgType type, const QMessageLogContext &, const QString &text)
{
  char t[400];
  const wchar_t *w = (const wchar_t *)text.utf16();
  int n = 0, slashes = 0;
  /* Qt names the address of a picture it could not get, and with it a path on the user's server: only the start of it is written */
  for (; w[n] && n < 399; n++) { t[n] = w[n] < 128 ? (char)w[n] : '?'; if (w[n] == '?' && slashes) { n++; break; } if (w[n] == ':' && w[n + 1] == '/') slashes = 1; }
  t[n] = 0;
  LOG("[qt %d] %s", (int)type, t);
}

extern "C" int ihu_main(void)
{
  static prog_args args;
  static char app[300];
  wchar_t dir[260], path[320], qdir[300];
  int n = (int)GetModuleFileNameW(0, dir, 260), i;
  while (n > 0 && dir[n - 1] != L'\\') n--;
  dir[n] = 0;                                              /* ...0x0000005A\app\ */
  int b = n - 1;
  while (b > 0 && dir[b - 1] != L'\\') b--;
  for (i = 0; i < b; i++) g_base[i] = dir[i];
  for (i = 0; i < n - 1; i++) app[i] = (char)dir[i];       /* the store installs to plain names only */
  args_get(&args);
  if (args.argc < 3) {                                     /* not started by the unit: only the core, for the emulator (tests/emulate.py) */
    core_start(0, app, args.argc > 1 ? args.argv[1] : 0);
    crash_watch();
    out_start("\\HDD3\\dump", 1);
    return api_serve(API_PORT) ? 1 : 0;
  }
  core_prepare(0, app);
  crash_watch();
  LOG("[view] build %d, %d arguments, ihu_main at %x", ST_VERSION_CODE, args.argc - 1, (unsigned)(size_t)ihu_main);
  permit_enable(1);
  core_start(0, app, 0);
  pl_thread(api_thread, (void *)(size_t)API_PORT);

  wsprintfW(qdir, L"%sqml", dir);
  wsprintfW(path, L"%s\\main.qml", qdir);
  /* Qt objects live for the whole process: allocated generously, never freed */
  qInstallMessageHandler(on_qt_message);
  new (ihu_alloc(1024)) QGuiApplication(args.argc, args.argv, 0x050100);
  QQuickView *view = new (ihu_alloc(1024)) QQuickView(0);
  LOG("[view] Qt is up");
  view->setResizeMode(QQuickView::SizeRootObjectToView);
  {                                                        /* the whole screen, see-through, as the unit composes apps */
    QSurfaceFormat f = view->window()->requestedFormat();
    f.setSamples(8);                                       /* as in Homebrew and Doom, whose windows are known to come up */
    view->window()->setFormat(f);
    view->window()->resize(768, 1024);
    view->quickWindow()->setColor(QColor(Qt::transparent));
    view->quickWindow()->setClearBeforeRendering(true);
  }
  PlexShell *shell = shell_start(view);
  permit_start();
  view->setSource(QUrl::fromLocalFile(qs(path)));
  if (!view->rootObject()) {                               /* this unit's Qt lacks something it uses: never just a black tile */
    LOG("[view] main.qml cannot be loaded (see above): the plain page instead");
    wsprintfW(path, L"%s\\Rescue.qml", qdir);
    view->setSource(QUrl::fromLocalFile(qs(path)));
  }
  shell_qml_loaded(shell);
  car_start();
  dim_start();
  sound_start();
  video_start();
  LOG("[view] entering the event loop");
  int rc = QGuiApplication::exec();
  LOG("[view] exit %d", rc);
  player_leave(1500);                                      /* the server is told where it was left */
  permit_stop();
  video_end(2500);
  return rc;
}
