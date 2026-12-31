"""test_preview.py silent|output <folder> - the films in the preview's window (tools/film.py): there, in order, in step with the sound"""
import os
import sys

sys.path[:0] = [os.path.dirname(os.path.abspath(__file__)), os.path.join(os.path.dirname(os.path.dirname(os.path.abspath(__file__))), "tools")]
from screenkit import Screen  # noqa: E402
from film import Film  # noqa: E402
from test_core import Rig, ok  # noqa: E402


def run(real_output, folder):
    film = Film()
    # through the PC's own output only the film without sound: nobody wants a tone out of the speakers
    r = Rig(more=("--show", str(film.port)) + (() if real_output else ("--silent", "1")))
    try:
        s = Screen(r.c)
        film.show_in(s.view)
        late, look = [], film.look

        def watched():
            n = len(film.drawn)
            look()
            if len(film.drawn) > n:
                late.append(film.ms - film.drawn[-1])
        film.timer.timeout.disconnect()
        film.timer.timeout.connect(watched)
        r.pms.mute = real_output
        ok(s.until(lambda: s.says("Continue Watching")), s.texts())
        r.c.post("play", id=r.film(), list="", ms=0)
        r.going(500)
        s.tap("bar")
        ok(s.until(lambda: len(film.drawn) > 10, 10), (r.play(), film.drawn))
        film.drawn.clear(); late.clear(); a = r.play()["ms"]; s.wait(5); b = r.play()["ms"]; t = list(film.drawn)
        ok(4600 < b - a < 5500, "the clock: %d ms in 5 s" % (b - a))
        ok(len(t) >= 118 and t == sorted(set(t)), "%d pictures in 5 s, %s" % (len(t), t[:20]))
        late.sort(); ok(late[len(late) * 9 // 10] <= 60, "late: %s" % late[-10:])
        ok(film.item.isVisible() and film.item.width() == 748, "its place")
        im = s.view.grabWindow(); x, y, w, h = s.films[-1]
        colours = {im.pixelColor(int(x + w * i / 12), int(y + h * j / 8)).name() for i in range(1, 12) for j in range(1, 8)}
        ok(len(colours) > 8, "not a picture: %s" % colours)
        im.save(os.path.join(folder, "film-%s.png" % ("output" if real_output else "silent")))
        r.c.post("seek", ms=25000); film.drawn.clear()
        ok(s.until(lambda: len(film.drawn) > 20, 10), "nothing after a jump")
        there = [x for x in film.drawn if x > 15000]      # one or two may still have been from before
        ok(min(there) >= 24700 and there == sorted(there), film.drawn)
        r.c.post("act", what="pause"); s.wait(.6); n = len(film.drawn); s.wait(1.5); ok(len(film.drawn) == n, "it goes on in the pause")
        r.c.post("act", what="resume"); ok(s.until(lambda: len(film.drawn) > n + 20, 5), "it does not go on")
        r.c.post("seek", ms=3000); s.wait(.3); film.drawn.clear(); ok(s.until(lambda: len(film.drawn) > 20, 10), "nothing after a jump back"); ok(max(film.drawn) < 6000, film.drawn)
        print("ok    %s: %d pictures in 5 s, shown %d ms after their time at the median" % ("through the PC's output" if real_output else "silent", len(t), late[len(late) // 2]))
    finally:
        r.close()
        film.close()


if __name__ == "__main__":
    run(sys.argv[1] == "output", sys.argv[2])
    sys.stdout.flush()
    os._exit(0)
