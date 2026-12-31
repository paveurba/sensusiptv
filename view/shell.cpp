/* shell.cpp - the app's dealings with the unit's HMI: where on the screen it may draw, and when; the keys beside the knob; the text of the
 * collapsed tile; and the place of a film's picture, which the QML gives.
 *
 * From Homebrew (SPAppstore) and Android Auto+, where it runs on a car. The sequence follows sls13n's sensus-sdk.
 *
 * Built with ihu/toolchain.py and no Qt headers, so the object that receives Qt signals has its
 * meta-object written out by hand below (what moc would generate for a class with seven slots). */
#include "view.h"

/* ---- meta-object of PlexShell ------------------------------------------------ */

static const struct {
  QByteArrayData data[9];
  char chars[65];
} shell_strings = {
  { /* offset = where the text starts, counted from its own entry */
    { -1, 9, 0, 9 * 16 - 0 * 16 + 0 },      /* 0 "PlexShell" */
    { -1, 6, 0, 9 * 16 - 1 * 16 + 10 },      /* 1 "onWill" */
    { -1, 0, 0, 9 * 16 - 2 * 16 + 17 },      /* 2 "" */
    { -1, 5, 0, 9 * 16 - 3 * 16 + 18 },      /* 3 "onDid" */
    { -1, 7, 0, 9 * 16 - 4 * 16 + 24 },      /* 4 "onFrame" */
    { -1, 6, 0, 9 * 16 - 5 * 16 + 32 },      /* 5 "onFull" */
    { -1, 9, 0, 9 * 16 - 6 * 16 + 39 },      /* 6 "onCommand" */
    { -1, 7, 0, 9 * 16 - 7 * 16 + 49 },      /* 7 "onPlace" */
    { -1, 6, 0, 9 * 16 - 8 * 16 + 57 },      /* 8 "onDraw" */
  },
  "PlexShell\0onWill\0\0onDid\0onFrame\0onFull\0onCommand\0onPlace\0onDraw\0"
};

static const unsigned shell_data[] = {
  7,        /* revision */
  0,        /* class name */
  0, 0,     /* class info */
  7, 14,    /* methods: count, offset */
  0, 0,     /* properties */
  0, 0,     /* enums */
  0, 0,     /* constructors */
  0,        /* flags */
  0,        /* signal count */
  /* slots: name, argc, parameters, tag, flags (public slot) */
  1, 0, 49, 2, 0x0a,
  3, 0, 50, 2, 0x0a,
  4, 0, 51, 2, 0x0a,
  5, 0, 52, 2, 0x0a,
  6, 0, 53, 2, 0x0a,
  7, 0, 54, 2, 0x0a,
  8, 0, 55, 2, 0x0a,
  /* parameters: return type only (QMetaType::Void) */
  43, 43, 43, 43, 43, 43, 43,
  0
};

class PlexShell;
static void shell_static_metacall(QObject *o, QMetaObject::Call c, int id, void **a);
static QMetaObject shell_meta = { { 0 /* QObject's, set at start */, &shell_strings, shell_data, shell_static_metacall, 0, 0 } };

/* ---- the collapsed tile ----------------------------------------------------------- */

/* What the home screen shows while the app's tile is collapsed, or another app is in it, is what the app itself
 * registers: a name and a picture (QIVIBuiltInSystemUI::registerAppDescriptions). The manifest's icons are for the
 * menu. The unit draws the last description over the open app too, so there it has to be empty. (As in sls13n's
 * sensus-capture, MIT licence, whose tile shows both on a car.)
 * The three strings are passed as addresses, and the function called destroys them. Each text has room for 63 bytes. */
typedef void (*register_fn)(void *ui, void *name, void *spoken, void *picture, int slider, unsigned, unsigned, unsigned, int);
static register_fn register_app;
static wchar_t tile_picture[320];

static void put_text(void *at, const wchar_t *s) { new (at) QString(QString::fromWCharArray((const ushort_t *)s, (int)ihu_wcslen(s))); }

static void describe(QIVIBuiltInSystemUI *ui, bool collapsed, const wchar_t *name)
{
  void *text[3];
  if (!register_app) return;
  put_text(&text[0], collapsed ? name : L"");
  put_text(&text[1], L"");
  put_text(&text[2], collapsed ? tile_picture : L"");
  register_app(ui, &text[0], &text[1], &text[2], 0, 0, 0, 0, 0);
}

/* ---- the buttons beside the knob ------------------------------------------------ */

/* The unit's Qt gives the app that has the sound three buttons as keys (qwindows.dll, QVICIFUserInterfaceEventCallback). */
static const char *button(int qt_key)
{
  switch (qt_key) {
  case 0x01000080: case 0x01000085: case 0x01000086: return "toggle";     /* Qt::Key_MediaPlay, Pause, TogglePlayPause */
  case 0x01000083: return "next";
  case 0x01000082: return "prev";
  }
  return 0;
}

static bool same(const char *a, const char *b) { while (*a && *a == *b) a++, b++; return *a == *b; }

/* ---- the handshake --------------------------------------------------------------- */

class PlexShell : public QObject {
public:
  QQuickView *const view;

  PlexShell(QQuickView *v, QIVIBuiltInSystemUI *ui)
    : QObject(0), view(v), sysui(ui), timer(0), ticks(0), changing(false), allowed(false), loaded(false), frames(0), blank(0), beat(0), beats(0),
      described(0), told_keys(0), pressed(0), shown(-1), px(0), py(0), pw(0), ph(0), last(), showing() { }

  const QMetaObject *metaObject() const override { return &shell_meta; }
  void *qt_metacast(const char *name) override { return name && same(name, "PlexShell") ? this : QObject::qt_metacast(name); }
  int qt_metacall(QMetaObject::Call c, int id, void **a) override
  {
    id = QObject::qt_metacall(c, id, a);
    if (id < 0) return id;
    if (c == QMetaObject::InvokeMetaMethod) {
      if (id < 7) shell_static_metacall(this, c, id, a);
      id -= 7;
    }
    return id;
  }

  QObject *root() { return reinterpret_cast<QObject *>(view->rootObject()); }
  void set(const char *name, int v) { if (root()) root()->setProperty(name, QVariant(v)); }

  /* The HMI is about to change this app's place, or the user has begun to swipe to another pane: say "go
   * ahead" and stay on the screen, as Volvo's own apps do. onDid says how it ended. */
  void onWill()
  {
    changing = true;
    picture();
    described = 0;                                     /* given anew after every change, as the unit may have shown another app */
    watch();
    sysui->reportWillSetWidgetStateCompleted(QIVIBuiltInSystemUI::PausingResultNoCapture);
  }

  /* the change is done: take the new place and report at once */
  void onDid()
  {
    changing = false;
    applyLayout();
    picture();
    sysui->reportDidSetWidgetStateCompleted(QIVIBuiltInSystemUI::DrawingResultFirstDrawCompleted);
    watch();
  }

  void onFrame() { if (!frames++) LOG("[view] first frame drawn"); }
  void onFull() { LOG("[view] full screen asked for"); if (sysui) sysui->requestFullScreenView(); }
  void onCommand(void **) {}

  /* picture(x, y, w, h) of main.qml: where on the screen a film's picture belongs; no width: nowhere */
  void onPlace(void **a)
  {
    if (!a || !a[1] || !a[2] || !a[3] || !a[4]) return;
    px = *(int *)a[1]; py = *(int *)a[2]; pw = *(int *)a[3]; ph = *(int *)a[4];
    shown = -1;
    picture();
  }

  /* everything sent to the window comes past here first */
  bool eventFilter(QObject *, QEvent *e) override
  {
    int type = e->type();
    if (type != QEvent::KeyPress && type != QEvent::KeyRelease) return false;
    QKeyEvent *k = reinterpret_cast<QKeyEvent *>(e);
    const char *key = button(k->key());
    if (told_keys++ < 60) LOG("[view] key %x %s", k->key(), type == QEvent::KeyPress ? "down" : "up");
    if (!key) return false;
    if (k->isAutoRepeat()) return true;
    /* at times only the end of a press is told */
    if (type == QEvent::KeyPress) { pressed = k->key(); player_act(key); }
    else { if (pressed != k->key()) player_act(key); pressed = 0; }
    return true;
  }

  /* the QML is there: show the window if the unit already gave the app its place */
  void start()
  {
    loaded = true;
    beat = startTimer(20, Qt::CoarseTimer);
    if (!sysui) {                                      /* no way to ask the unit: just show it */
      last.x = 10; last.y = 56; last.width = 748; last.height = 856; last.layoutState = 4;
      place(last);
      render(true);
      return;
    }
    applyLayout();
    watch();
  }

  /* The window covers the whole screen and stays there; the app moves inside it (qml/main.qml). */
  void applyLayout()
  {
    if (!sysui) return;
    SystemUI_LayoutInfo l = sysui->getWidgetAttribute();
    int now = l.layoutState == 2 ? 1 : 2;
    if (described != now) { described = now; tile(true); }
    if (changing && l.layoutState != 3 && l.layoutState != 4) return;      /* on its way out: as it is until onDid */
    if (l.x != last.x || l.y != last.y || l.width != last.width || l.height != last.height || l.secondaryY != last.secondaryY || l.layoutState != last.layoutState) {
      last = l;
      LOG("[view] layout x=%d y=%d w=%d h=%d free from %d,%d state=%u", l.x, l.y, l.width, l.height, l.secondaryX, l.secondaryY, l.layoutState);
      place(l);
    }
    render(l.layoutState == 3 || l.layoutState == 4);    /* on the home screen, full screen */
  }

  void place(const SystemUI_LayoutInfo &l)
  {
    set("safeX", l.x); set("safeY", l.y); set("safeWidth", l.width); set("safeHeight", l.height); set("touchY", l.secondaryY); set("layoutState", (int)l.layoutState);
    shown = -1;
    picture();
  }

  /* The film's picture lies over all that the QML draws, so it goes at once when something else has to be seen there. */
  void picture()
  {
    int on = allowed && !changing && pw > 0 && ph > 0 && (last.layoutState == 3 || last.layoutState == 4) && player_picture_on();
    if (on == shown) return;
    shown = on;
    video_seen(on || (pw > 0 && ph > 0 && allowed && !changing));
    if (on) screen_place(px, py, pw, ph); else screen_place(0, 0, 0, 0);
    view->quickWindow()->update();
  }

  /* the collapsed tile says what plays */
  void tile(bool force)
  {
    static player_now n;
    static wchar_t w[64];
    if (described != 1) { if (force && sysui) describe(sysui, false, L""); return; }
    player_showing(&n);
    if (!force && same(n.title, showing.title)) return;
    showing = n;
    char t[60];                                        /* the unit has room for 63 bytes */
    unsigned i = 0;
    for (; n.title[i] && i < 56; i++) t[i] = n.title[i];
    while (i && n.title[i] && ((unsigned char)n.title[i] & 0xC0) == 0x80) i--;      /* not through the middle of a letter */
    t[i] = 0;
    if (!n.kind || !t[0] || MultiByteToWideChar(65001, 0, t, -1, w, 64) <= 0) wsprintfW(w, L"Plex");
    if (sysui) describe(sysui, true, w);
  }

protected:
  /* right after a change the unit may not have settled the place yet: ask again for six seconds */
  void timerEvent(QTimerEvent *e) override
  {
    if (e->timerId() == beat) { onBeat(); return; }
    applyLayout();
    /* shown for two seconds and nothing drawn: the window is hidden and shown again, which brought the first frame of Homebrew's early versions */
    if (allowed && !frames && ++blank % 8 == 0) {
      LOG("[view] no frame drawn yet: the window is shown again");
      view->window()->hide();
      view->window()->show();
      view->window()->requestActivate();
      if (blank < 40) ticks = 24;
    }
    if (--ticks <= 0 && timer) { killTimer(timer); timer = 0; }
  }

private:
  /* fifty times a second: a picture of a film whose time has come is reason to draw the window again */
  void onBeat()
  {
    picture();
    if (shown == 1 && video_due()) view->quickWindow()->update();
    if (beats % 5 == 0) permit_beat();
    if (beats % 50 == 0) tile(false);
    if (++beats % 15000 == 0) LOG("[view] %u frames drawn, state %u", frames, last.layoutState);
  }

  void watch()
  {
    ticks = 24;
    if (!timer) timer = startTimer(250, Qt::CoarseTimer);
  }

  void render(bool on)
  {
    if (on == allowed || (on && !loaded)) return;
    allowed = on;
    LOG("[view] window %s", on ? "shown" : "hidden");
    if (!on) { picture(); view->window()->hide(); return; }
    view->window()->show();
    view->window()->requestActivate();
    picture();
  }

  QIVIBuiltInSystemUI *sysui;
  int timer, ticks;
  bool changing, allowed, loaded;
  unsigned frames, blank;
  int beat;                                            /* the timer of onBeat */
  unsigned beats;
  int described;                                       /* the tile: 0 to be given, 1 name and picture, 2 empty */
  unsigned told_keys;
  int pressed;
  int shown;                                           /* the film's picture: 1 on the screen, 0 not, -1 to be given anew */
  int px, py, pw, ph;
  SystemUI_LayoutInfo last;
  player_now showing;
};

static void shell_static_metacall(QObject *o, QMetaObject::Call c, int id, void **a)
{
  PlexShell *s = static_cast<PlexShell *>(o);
  if (c != QMetaObject::InvokeMetaMethod) return;
  if (id == 0) s->onWill();
  else if (id == 1) s->onDid();
  else if (id == 2) s->onFrame();
  else if (id == 3) s->onFull();
  else if (id == 4) s->onCommand(a);
  else if (id == 5) s->onPlace(a);
  else if (id == 6) screen_draw();                     /* on Qt's drawing thread: touches nothing of the object */
}

static bool link_signal(QObject *sender, const char *signal, QObject *receiver, const char *slot, const char *what, Qt::ConnectionType how = Qt::AutoConnection)
{
  /* "2" and "1" are what Qt's SIGNAL() and SLOT() macros put in front */
  QMetaObject::Connection c = QObject::connect(sender, signal, receiver, slot, how);
  LOG("[view] connect %s: %s", what, c.d_ptr ? "ok" : "FAILED");
  return c.d_ptr != 0;
}

/* ---- IVIExtension.dll, loaded while running ------------------------------------------ */

struct LateImport { void **slot; const char *name; };
extern "C" LateImport late_IVIExtension[];                /* made by ihu/toolchain.py from qt.imports */

static bool load_ivi()
{
  HANDLE m = LoadLibraryW(L"IVIExtension.dll");
  if (!m) { LOG("[view] IVIExtension.dll cannot be loaded, error %u", GetLastError()); return false; }
  for (LateImport *f = late_IVIExtension; f->slot; f++) {
    wchar_t w[200];
    int i = 0;
    for (; f->name[i] && i < 199; i++) w[i] = (wchar_t)f->name[i];
    w[i] = 0;
    *f->slot = GetProcAddressW(m, w);
    if (!*f->slot) { LOG("[view] IVIExtension.dll has no %s", f->name); return false; }
  }
  register_app = (register_fn)GetProcAddressW(m, L"?registerAppDescriptions@QIVIBuiltInSystemUI@@QAAXVQString@@00W4SliderType@1@III_N@Z");
  if (!register_app) LOG("[view] IVIExtension.dll cannot register a name for the tile");
  wsprintfW(tile_picture, L"%sapp\\tile_icon.png", g_base);
  LOG("[view] IVIExtension.dll loaded");
  return true;
}

/* ---- setting it up ------------------------------------------------------------------- */

PlexShell *shell_start(QQuickView *view)
{
  QIVIBuiltInSystemUI *sysui = load_ivi() ? new (ihu_alloc(1024)) QIVIBuiltInSystemUI() : 0;
  shell_meta.d.superdata = qobject_meta_import;
  PlexShell *shell = new (ihu_alloc(sizeof(PlexShell) + 64)) PlexShell(view, sysui);
  view->object()->installEventFilter(shell);
  link_signal(view->object(), "2frameSwapped()", shell, "1onFrame()", "frameSwapped");
  if (screen_start()) link_signal(view->object(), "2afterRendering()", shell, "1onDraw()", "afterRendering", Qt::DirectConnection);
  if (sysui) {
    link_signal(sysui->object(), "2notifyWillSetWidgetState()", shell, "1onWill()", "notifyWillSetWidgetState");
    link_signal(sysui->object(), "2notifyDidSetWidgetState()", shell, "1onDid()", "notifyDidSetWidgetState");
    SystemUI_StartUpInfo st = sysui->requestGetStartUpInformation();
    LOG("[view] start-up info: resume=%u category=%u audio=%u", st.isResume, st.appCategory, st.audioPriority);
    sysui->requestSwitchImageOperationOnTile(true);
  }
  return shell;
}

void shell_qml_loaded(PlexShell *shell)
{
  QObject *root = reinterpret_cast<QObject *>(shell->view->rootObject());
  if (root) {
    link_signal(root, "2fullScreenAsked()", shell, "1onFull()", "fullScreenAsked");
    link_signal(root, "2command(int,int)", shell, "1onCommand()", "command");
    link_signal(root, "2picture(int,int,int,int)", shell, "1onPlace()", "picture");
  }
  else LOG("[view] the QML did not load");
  shell->start();
}
