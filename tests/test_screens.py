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


def inside(v, name, _=None):
    """the item lies wholly within the black place of the picture that holds it"""
    from PySide6.QtCore import QPointF
    i = v.find(name)
    r = i.parentItem().parentItem()
    p = i.mapToItem(r, QPointF(0, 0))
    return p.x() >= 0 and p.y() >= 0 and p.x() + i.width() <= r.width() and p.y() + i.height() <= r.height()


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
        def film(what, words):
            ok(v.until(lambda: what(*v.films[-1])), "%s: %s" % (words, v.films[-1]))
            x, y, w, h = v.films[-1]
            ok(abs(w / h - 16 / 9) < .02 and abs(x + w / 2 - 384) <= 1 and y >= 84 and y + h <= 940, "%s: not in its place: %s" % (words, v.films[-1]))
        film(lambda x, y, w, h: h == 561 and y == 168, "larger")
        v.wait(6.5); film(lambda x, y, w, h: h == 561 and y > 200, "alone"); ok(not v.find("toggle") and not v.says("Live"), "the rest does not go away"); v.picture("alone")
        v.tap("wake"); ok(v.find("toggle"), "the rest does not come back")
        v.tap("zoom"); ok(v.until(lambda: v.says("Fill"))); cut("fill"); film(lambda x, y, w, h: h == 561, "fill, with the rest")
        v.tap("picture"); film(lambda x, y, w, h: h == 856, "fill"); v.picture("fill"); v.tap("wake")
        v.tap("zoom"); ok(v.until(lambda: v.says("Whole"))); film(lambda x, y, w, h: w == 748, "whole"); cut("whole"); v.picture("whole"); v.tap("zoom"); ok(v.until(lambda: v.says("Larger")))
        v.tap("sound:1"); ok(c.state()["play"]["sound"] == 1)
        v.tap("toggle"); ok(v.until(lambda: v.says("Paused")), v.texts()); v.tap("toggle")
        c.post("test", parked=0); ok(v.until(lambda: v.films[-1][2] == 0 and v.says("passengers only")), "a picture while driving: %s" % v.texts()); v.picture("driving")
        v.tap("passenger"); ok(v.until(lambda: v.films[-1][2] > 0), "no picture after \"I'm not the driver\""); ok(not v.find("passenger"), "the question stays")
        c.post("test", parked=1); c.post("test", parked=0); v.wait(.4); ok(v.films[-1][2] > 0 and not v.find("passenger"), "asked twice in one drive")
        c.post("test", parked=1); ok(v.until(lambda: v.films[-1][2] > 0))
        c.post("test", parked=1, long=1); c.post("test", parked=0); ok(v.until(lambda: v.find("passenger")), "not asked after a long stop")
        c.post("test", pictures=2); ok(v.until(lambda: v.find("dare") and v.find("passenger")), "no question when the decoder failed: %s" % v.texts()); c.post("test", pictures=0)
        v.place(True); ok(v.until(lambda: v.find("passenger")), "no question in half"); v.wait(.6); v.picture("driving-half")
        ok(inside(v, "passenger"), "the question leaves its place in half")
        c.post("test", parked=1); ok(v.until(lambda: not v.find("passenger")))
        v.wait(.6); cut("player half"); v.picture("player-half")
        v.tap("back"); v.tap("back"); v.wait(.4); cut("home half"); ok(v.films[-1][2] == 0, "the picture stays over the other pages"); v.picture("home-half")
        v.place(False)
        v.tap("bar:stop"); ok(v.until(lambda: not v.find("bar:stop")), "the bar stays")
        v.tap("group:Sports"); v.tap("row:Sealed"); ok(v.until(lambda: v.says("encrypted")), v.texts()); cut("failed"); v.picture("failed")
        v.tap("stop"); v.tap("back"); v.tap("settings"); v.tap("report"); ok(v.until(lambda: v.says("There is no USB stick")), v.texts()); v.picture("settings"); cut("settings")
        v.tap("stands:No") if v.find("stands:No") else c.post("set", key="stands", value=0)
        ok(c.state()["set"]["stands"] == 0)
        w = [x for x in v.warnings if "Behavior" not in x]
        ok(not w, "\n".join(w[:20]))
        print("ok    screens")
    finally:
        c.close(); s.close()


main()
