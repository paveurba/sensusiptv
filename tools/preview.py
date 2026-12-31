#!/usr/bin/env python3
"""See and use the app on a PC: its real screen in a window and the real core behind it.

    python build.py host           once, and after changing the core
    python tools/preview.py        [--half] [--fresh] [playlist.m3u8]

  playlist    is taken over as if it lay on a USB stick
  --half      the half screen (748 x 397, the free part of the app's place on the home screen) and not the full one
  --fresh     forget the playlist and settings of the preview
  Sound comes out of the PC. The pictures of films are decoded by the app's own decoder, the one that runs in the car; how fast the car's
  processor is with it shows only there. The car counts as parked.
  H in the window changes between the two sizes. Needs PySide6 (pip install PySide6-Essentials)."""
import os
import shutil
import subprocess
import sys

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
ROOT = os.path.join(HERE, "build", "preview", "unit")
SVC = os.path.join(HERE, "build", "host", "iptvcore.exe")
sys.path[:0] = [HERE, os.path.join(HERE, "tools")]


def main():
    if not os.path.isfile(SVC):
        sys.exit("build the PC core first: python build.py host")
    try:
        from PySide6.QtCore import QUrl
        from PySide6.QtGui import QGuiApplication, QKeySequence, QShortcut
        from PySide6.QtQuick import QQuickView
    except ImportError:
        sys.exit("the preview needs PySide6: pip install PySide6-Essentials")
    if "--fresh" in sys.argv:
        shutil.rmtree(ROOT, ignore_errors=True)
    import build
    build.content(os.path.join(ROOT, "HDD3", "Qt", "0x0000005C", "app"))
    lists = [a for a in sys.argv[1:] if not a.startswith("--")]
    if lists:                                            # as "From USB" does
        data = os.path.join(ROOT, "HDD3", "Qt", "0x0000005C", "data")
        os.makedirs(data, exist_ok=True)
        shutil.copy(lists[0], os.path.join(data, "playlist.m3u"))
    from film import Film
    film = Film()
    service = subprocess.Popen([SVC, "--root", ROOT, "--show", str(film.port)], stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
    try:
        app = QGuiApplication(sys.argv[:1])
        view = QQuickView()
        view.setTitle("UpaTV - as in the car (H: half / full screen)")
        view.setResizeMode(QQuickView.ResizeMode.SizeRootObjectToView)
        view.setSource(QUrl.fromLocalFile(os.path.join(HERE, "qml", "main.qml")))
        if view.errors():
            sys.exit("\n".join(e.toString() for e in view.errors()))

        def size(half):
            view.rootObject().setProperty("layoutState", 3 if half else 4)
            view.resize(748, 397 if half else 856)
        size("--half" in sys.argv)
        view.rootObject().fullScreenAsked.connect(lambda: size(False))
        QShortcut(QKeySequence("H"), view).activated.connect(lambda: size(view.rootObject().property("layoutState") == 4))
        film.show_in(view)
        view.show()
        view.requestActivate()
        app.exec()
    finally:
        service.kill()
        film.close()


if __name__ == "__main__":
    main()
