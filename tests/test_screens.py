"""test_screens.py [folder for pictures] - taps through the real screens, in front of the real core and a stand-in station"""
import os
import sys
import urllib.parse

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from screenkit import Screen, lacking  # noqa: E402
from core import Core  # noqa: E402
from station import Station, pieces  # noqa: E402


def ok(c, why=""):
    if not c:
        raise AssertionError(why)


def main():
    bad = lacking()
    ok(not bad, "the unit's Qt 5.1 lacks: %s" % bad)
    pieces()
    s = Station()
    names = [("Latvijas TV", "Rīta kanāls %d" % i, "plain") for i in range(1, 70)] + [("Latvijas TV", "Šodien TV", "plain"), ("Sports", "Sealed", "sealed"), ("A group with a very long name that does not fit anywhere", "A channel with a very long name that does not fit anywhere either", "plain")]
    s.playlist = "#EXTM3U\n" + "".join('#EXTINF:0 group-title="%s",%s\n%s/live/%s/index.m3u8\n' % (g, n, s.url, k) for g, n, k in names)
    c = Core()
    v = Screen(c, pictures=sys.argv[1] if len(sys.argv) > 1 else None)
    try:
        def cut(page):
            ok(not v.narrow(), "%s: cut off: %s" % (page, v.narrow()))
        ok(v.until(lambda: v.says("Add your playlist")), v.texts())
        cut("wait"); v.picture("wait")
        v.tap("usb"); ok(v.until(lambda: v.says("There is no USB stick")), v.texts())
        v.tap("address"); v.type("a.b/c"); ok(v.says("https://a.b/c|"), v.texts()); cut("source"); v.picture("source")
        v.tap("back")
        ok(c.post("source", url=s.url + "/list.m3u")["ok"])
        v.tap("group:Latvijas TV"); ok(v.until(lambda: v.says("Rīta kanāls 1")), v.texts()); cut("list")
        v.tap("fav:Rīta kanāls 2"); ok(v.until(lambda: v.find("fav:Rīta kanāls 2").property("icon") == "star", 3), "the star stays empty"); v.picture("list")
        v.tap("back"); ok(v.until(lambda: v.find("group:Favourites")), v.texts()); cut("home"); v.picture("home")
        v.tap("search"); v.type("sodien"); ok(v.until(lambda: v.find("row:Šodien TV")), v.texts()); cut("search"); v.picture("search")
        v.tap("done"); v.tap("row:Šodien TV")
        ok(v.until(lambda: v.says("Live")), v.texts()); ok(v.until(lambda: v.films and v.films[-1][2] > 0), "no place for the picture"); cut("player"); v.picture("player")
        x, y, w, h = v.films[-1]
        ok(abs(w / h - 16 / 9) < .02 and x >= 10 and x + w <= 758, v.films[-1])
        v.tap("sound:1"); ok(c.state()["play"]["sound"] == 1)
        v.tap("toggle"); ok(v.until(lambda: v.says("Paused")), v.texts()); v.tap("toggle")
        c.post("test", parked=0); ok(v.until(lambda: v.films[-1][2] == 0 and v.says("when the car stands still")), "a picture while driving: %s" % v.texts()); v.picture("driving")
        c.post("test", parked=1); ok(v.until(lambda: v.films[-1][2] > 0))
        v.place(True); v.wait(.6); cut("player half"); v.picture("player-half")
        v.tap("back"); v.tap("back"); v.wait(.4); cut("home half"); ok(v.films[-1][2] == 0, "the picture stays over the other pages"); v.picture("home-half")
        v.place(False)
        v.tap("bar:stop"); ok(v.until(lambda: not v.find("bar:stop")), "the bar stays")
        v.tap("group:Sports"); v.tap("row:Sealed"); ok(v.until(lambda: v.says("encrypted")), v.texts()); cut("failed"); v.picture("failed")
        v.tap("stop"); v.tap("back"); v.tap("settings"); v.picture("settings"); cut("settings")
        v.tap("stands:No") if v.find("stands:No") else c.post("set", key="stands", value=0)
        ok(c.state()["set"]["stands"] == 0)
        w = [x for x in v.warnings if "Behavior" not in x]
        ok(not w, "\n".join(w[:20]))
        print("ok    screens")
    finally:
        c.close(); s.close()


main()
