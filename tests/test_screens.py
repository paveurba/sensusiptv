"""test_screens.py [full1|full2|half1|half2] [folder] - the real screens, off the screen, in front of the real core (the PC build) and the stand-ins. With a folder it
keeps pictures of what it saw."""
import os
import subprocess
import sys
import time

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mock_pms  # noqa: E402


PARTS = ("full1", "full2", "half1", "half2")          # both sizes, each in two parts that run side by side


def ok(cond, why=""):
    if not cond:
        raise AssertionError(why)


def clean(s):
    ok(not [w for w in s.warnings if "Error transferring" not in w and "Cannot open" not in w and "Connection" not in w], s.warnings[:12])


def second(r, s, tile, shot, home):
    c, lib = r.c, r.pms.lib
    s.tap("lib:Series")
    s.tap("card:Signal House", .6)
    s.tap("card:Season 2", .8)
    ok(s.until(lambda: s.says("Two Lines Open")), s.texts())
    s.wait(.5)
    shot("12-episodes")
    s.tap("row:2. Static" if s.find("row:2. Static") else "row:Static", .8)
    ok(s.until(lambda: s.says("Season 2, episode 2")), s.texts())
    shot("13-episode")
    s.tap("watched", .8)
    ok(s.until(lambda: any(a[1] == "/:/scrobble" for a in r.pms.asked)))
    home()
    s.tap("search")
    s.type("low")
    ok(s.until(lambda: tile or s.says("Low Tide")), s.texts())
    shot("14-search")
    s.tap("done")
    ok(s.until(lambda: s.says("Low Tide") and s.says("Low Bridges")), s.texts())
    s.tap("card:Low Tide", .6)
    s.tap("back", .6)
    ok(s.until(lambda: s.says("Low Bridges")), "the search is gone on the way back")
    s.tap("back")
    s.tap("playlists", .6)
    s.tap("card:For the road", .6)
    ok(s.until(lambda: s.says("Blue Hour")), s.texts())
    home()
    s.tap("settings")
    s.wait(.3)
    shot("15-settings")
    s.tap("quality:High")
    s.tap("subs:Large")
    s.tap("next:No")
    ok(s.until(lambda: c.state()["set"] == {"quality": 3, "next": 0, "display": 1, "subs": 150, "decoder": 0, "stands": 0}), c.state()["set"])
    s.tap("people", .5)
    shot("16-people")
    s.tap("user:Guest \u00e9", .4)
    for k in "9999":
        s.tap("pin:" + k, .05)
    ok(s.until(lambda: s.says("not the right PIN")), s.texts())
    shot("17-pin")
    for k in "1234":
        s.tap("pin:" + k, .05)
    ok(s.until(lambda: c.state()["user"] == "Guest \u00e9" and s.says("Continue Watching")), (c.state()["user"], s.texts()))
    r.pms.down = True
    r.tv.down = True
    s.tap("lib:Films", .6)
    ok(s.until(lambda: s.says("No connection to your server")), s.texts())
    c.stop()
    s.wait(.3)
    port = s.core.property("base")
    c.start()
    s.core.setProperty("base", "http://127.0.0.1:%d/api/" % c.port)
    c.phase("offline", 20)
    r.pms.down = r.tv.down = False
    s.tap("settings") if s.find("settings") else None
    c.post("refresh")
    c.phase("ready", 20)
    home()
    ok(s.until(lambda: s.says("Continue Watching")), s.texts())
    s.tap("settings")
    s.tap("logout")
    ok(c.state()["phase"] == "ready", "one tap has logged out")
    s.tap("logout")
    ok(s.until(lambda: s.says("no password is typed")), s.texts())
    clean(s)


def tour(tile, folder, part):
    from screenkit import Screen, lacking
    from test_core import Rig
    ok(not lacking(), lacking())
    r = Rig(login=False)
    s = Screen(r.c, tile=tile, pictures=folder)
    n = "half" if tile else "full"
    shot = lambda name: s.picture("%s-%s" % (n, name))

    def page():
        h = s.core.property("here")
        return (h.toVariant() if hasattr(h, "toVariant") else h)["page"]

    def home():
        for _ in range(12):
            if page() == "home":
                return
            try:
                s.tap("back", seconds=1)
            except AssertionError:                # the app has gone there by itself meanwhile
                s.wait(.2)
        ok(False, "home is not reached")
    try:
        c, lib = r.c, r.pms.lib
        ok(s.until(lambda: s.says("no password is typed")), s.texts())
        shot("01-welcome")
        s.tap("login")
        ok(s.until(lambda: s.says("Q000")), s.texts())
        s.wait(.3)
        shot("02-login")
        r.tv.confirm()
        ok(s.until(lambda: s.says("Continue Watching")), s.texts())
        s.wait(1.2)
        shot("03-home")
        ok(s.says("The Long Harbour") and s.says("Films"), s.texts())
        if part == 2:
            return second(r, s, tile, shot, home)
        s.tap("lib:Films")
        ok(s.until(lambda: s.says("A Quiet Engine")), s.texts())
        s.wait(.8)
        shot("04-films")
        s.tap("tab:Unwatched")
        ok(s.until(lambda: not s.says("Eight Bridges") and s.says("Copper Sky")), s.texts())
        s.tap("tab:Genres")
        ok(s.until(lambda: s.says("Sea stories")), s.texts())
        s.tap("row:Drama")
        ok(s.until(lambda: s.says("Winter Post") and s.says("Drama")), s.texts())
        s.tap("back")
        s.tap("back")
        s.tap("card:The Long Harbour", .8)
        ok(s.until(lambda: s.says("lighthouse keeper")), s.texts())
        shot("05-detail")
        s.tap("Resume at 0:16")
        ok(s.until(lambda: s.films and s.films[-1][2] > 0 and (c.state()["play"] or {}).get("ms", 0) > 16500), (s.films, c.state()["play"]))
        s.wait(1)
        x, y, w, h = s.films[-1]
        ok(abs(w / h - 852 / 480) < .02 and x >= 10 and x + w <= 758 and y >= (263 if tile else 84), s.films[-1])
        for i in s.items():                       # nothing to press lies under the picture
            if i.metaObject().className().startswith("QQuickMouseArea") and i.isEnabled():
                p = i.mapToScene(s.QPointF(0, 0))
                ok(p.x() + i.width() <= x + 1 or p.x() >= x + w - 1 or p.y() + i.height() <= y + 1 or p.y() >= y + h - 1, "%s lies under the picture" % i.objectName())
        s.film_picture = (x, y, w, h)
        shot("06-film")
        s.tap("plus")
        ok(s.until(lambda: c.state()["play"] is None or c.state()["play"]["ms"] > 36000, 5), c.state()["play"])
        s.until(lambda: c.state()["play"] is None, 8)
        ok(s.until(lambda: s.films[-1][2] == 0 and s.says("lighthouse keeper")), "the end of the film does not lead back")
        s.tap("restart" if s.find("restart") else "play")
        ok(s.until(lambda: s.films[-1][2] > 0), s.films[-3:])
        s.tap("options2" if tile else "options")
        ok(s.says("No subtitles") and s.says("English (SRT)") and (not tile or s.films[-1][2] == 0), s.texts())
        shot("07-options")
        s.tap("stream:Svenska (SRT)", .6)
        ok(s.until(lambda: r.pms.streams["subtitle"] == 4))
        s.tap("toggle", .5)
        ok(s.until(lambda: c.state()["play"]["state"] == "paused"), c.state()["play"])
        c.post("test", parked=0)
        s.wait(.5)
        ok(s.films[-1][2] > 0, "off by default: the picture stays")
        c.post("set", key="stands", value=1)
        ok(s.until(lambda: s.films[-1][2] == 0 and s.says("when the car stands still")), s.texts())
        s.wait(.4)
        shot("08-driving")
        c.post("test", parked=1)
        s.tap("back")
        ok(s.until(lambda: s.find("bar:toggle") is not None and s.films[-1][2] == 0), s.films[-1])
        home()
        s.tap("lib:Music")
        s.tap("card:Night Tram", .6)
        s.tap("card:Last Stop", .6)
        ok(s.until(lambda: s.says("Slack Water")), s.texts())
        shot("09-album")
        s.tap("row:Blue Hour")
        ok(s.until(lambda: (c.state()["play"] or {}).get("state") == "playing" and c.state()["play"]["now"]["n"] == "Blue Hour"), c.state()["play"])
        s.wait(1)
        shot("10-song")
        ok(s.films[-1][2] == 0)
        s.tap("queue2" if tile else "queue", .6)
        ok(s.says("Home Again") and s.says("Queue  (5)"), s.texts())
        shot("11-queue")
        s.tap("queue:Signals", .6)
        ok(s.until(lambda: c.state()["play"]["at"] == 3), c.state()["play"])
        s.tap("back")
        s.tap("back")
        s.tap("shuffleall" if tile else "shuffle", 1)
        ok(s.until(lambda: c.state()["play"]["shuffle"] == 1), c.state()["play"])
        s.tap("stop2" if tile else "stop", .6)
        ok(s.until(lambda: s.find("back") and s.says("Last Stop")), s.texts())
        home()
        clean(s)
    except AssertionError:
        print("\n".join(s.warnings[-8:]), "\n" + c.log()[-1500:])
        s.picture("%s-failed-%d" % (n, part), os.path.join(mock_pms.HERE, "build"))
        raise
    finally:
        r.close()


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8", errors="replace")
    mock_pms.media()
    a = [x for x in sys.argv[1:] if x in PARTS]
    folder = next((x for x in sys.argv[1:] if x not in PARTS), None)
    if len(a) != 1:                               # all at once, each in a program of its own
        ps = [(k, subprocess.Popen([sys.executable, os.path.abspath(__file__), k] + ([folder] if folder else []), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace")) for k in PARTS]
        bad = 0
        for k, p in ps:
            out = p.communicate()[0]
            print("%s  screens, %s%s" % ("FAIL" if p.returncode else "ok  ", k, "\n" + out if p.returncode else ""))
            bad |= p.returncode
        sys.exit(bad)
    t = time.time()
    tour(a[0].startswith("half"), folder, int(a[0][-1]))
    print("ok %.0f s" % (time.time() - t), flush=True)
    os._exit(0)
