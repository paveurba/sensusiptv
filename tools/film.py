"""film.py - the pictures of a film in the window of the preview: takes them from the PC core (core/pc_out.c, out_show), which decodes them with
the app's own decoder, the one that runs in the car, and draws each when the core's clock, which is that of the sound, has come to it."""
import heapq
import socket
import struct
import threading

from PySide6.QtCore import QRectF, QTimer
from PySide6.QtGui import QImage
from PySide6.QtQuick import QQuickPaintedItem


class Picture(QQuickPaintedItem):
    def __init__(self, parent):
        super().__init__(parent)
        self.image = None
        self.setZ(1000)                                # over everything, as in the car

    def paint(self, painter):
        if self.image is not None:
            painter.drawImage(QRectF(0, 0, self.width(), self.height()), self.image)


class Film:
    def __init__(self):
        self.s = socket.socket()
        self.s.bind(("127.0.0.1", 0))
        self.s.listen(1)
        self.port = self.s.getsockname()[1]
        self.lock = threading.Lock()
        self.epoch = self.ms = self.n = 0
        self.waiting = []                              # (time, number, w, h, bytes): they come in the order in which they were coded
        self.item = None
        self.drawn = []                                # the times of the pictures shown, for tests/test_preview.py
        threading.Thread(target=self.take, daemon=True).start()

    def take(self):
        try:
            c, _ = self.s.accept()
            f = c.makefile("rb")
            while True:
                head = f.read(24)
                if len(head) < 24:
                    return
                kind, epoch, ms, w, h, n = struct.unpack("<6I", head)
                data = f.read(n)
                with self.lock:
                    if epoch != self.epoch:
                        self.epoch, self.ms, self.waiting = epoch, 0, []
                    if kind == 1:
                        self.ms = ms
                    else:
                        self.n += 1
                        heapq.heappush(self.waiting, (ms, self.n, w, h, data))
        except OSError:
            pass

    def show_in(self, view):
        self.item = Picture(view.contentItem())
        view.rootObject().picture.connect(self.place)
        self.timer = QTimer()
        self.timer.setTimerType(self.timer.timerType().PreciseTimer)
        self.timer.timeout.connect(self.look)
        self.timer.start(8)

    def place(self, x, y, w, h):
        self.item.setX(x)
        self.item.setY(y)
        self.item.setWidth(w)
        self.item.setHeight(h)
        self.item.setVisible(w > 0)

    def look(self):
        new = None
        with self.lock:
            while self.waiting and self.waiting[0][0] <= self.ms:
                new = heapq.heappop(self.waiting)
            now = self.ms
        if new and self.drawn and 0 <= self.drawn[-1] - new[0] < 300:      # it came too late: a later one is on the screen, as in view/video.c
            new = None
        if new and now - new[0] < 300:                 # older ones are only what the decoder needs to get to the place of a jump
            ms, _, w, h, data = new
            self.drawn.append(ms)
            self.item.image = QImage(data, w, h, w * 4, QImage.Format.Format_RGB32).copy()
            self.item.update()

    def close(self):
        self.s.close()
