"""test_core.py - the core (this computer's build) in front of a stand-in station. Each case has its own; they run side by side."""
import os
import sys
import time
import traceback
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from core import Core  # noqa: E402
from station import Station, pieces  # noqa: E402

CASES = []


def case(f):
    CASES.append(f)
    return f


def ok(cond, why=""):
    if not cond:
        raise AssertionError(why)


NAMES = ["plain", "moved", "choice", "refused", "sealed", "recording", "page", "h265", "holes", "half", "liar", "dots"]


class Rig:
    def __init__(self, dump=False, text=None):
        self.s = Station()
        self.s.playlist = text or "\ufeff#EXTM3U\r\n" + "".join('#EXTINF:0 tvg-rec="0" group-title="%s",%s\r\n%s/%s/%s/index.m3u8\r\n' % (
            "Good" if i < 3 else "Bad, or odd", n, self.s.url, "moved" if n == "moved" else "live", n) for i, n in enumerate(NAMES))
        self.c = Core(dump=dump)
        self.c.phase("empty")
        ok(self.c.post("source", url=self.s.url + "/list.m3u")["ok"])
        self.c.phase("ready")

    def play(self, name, **more):
        s = self.c.state()["serial"]
        k = [i["k"] for i in self.c.get("list")["items"] if i["n"] == name][0]
        r = self.c.post("play", k=k, s=s, **more)
        ok(r["ok"], r)

    def now(self):
        return self.c.state()["play"] or {}

    def going(self, ms=300, seconds=15):
        self.c.until(lambda: self.now().get("state") == "playing" and self.now()["ms"] >= ms, seconds, "it does not play: %s" % self.now())

    def fails(self, words):
        self.c.until(lambda: self.now().get("state") == "failed", 15, "it does not fail: %s" % self.now())
        ok(words in self.now()["why"], self.now()["why"])

    def close(self):
        self.c.close()
        self.s.close()


@case
def reads_playlists():
    t = '#EXTM3U\n#EXTINF:-1 tvg-name="a, b" group-title="Ziņas",Rīta Panorāma, HD\nhttp://a/1\n#EXTINF:0,Nākamais\n#EXTGRP:Pērn\nhttps://b/2|User-Agent=x\n\n#EXTINF:0,\nhttp://c/3\n#EXTINF:0,ftp\nftp://no\n#EXTINF:0,РОССИЯ\nhttp://d/4'
    r = Rig(text=t)
    i = r.c.get("list")["items"]
    ok([(x["n"], x["g"]) for x in i] == [("Rīta Panorāma, HD", "Ziņas"), ("Nākamais", "Pērn"), ("Channel", "Other"), ("РОССИЯ", "Other")], i)
    ok([g["n"] for g in r.c.get("groups")["groups"]] == [1, 1, 2])
    for q, n in (("rita", 1), ("PANORAMA hd", 1), ("nakam", 1), ("ā", 3), ("россия", 1), ("zzz", 0)):
        ok(r.c.get("list", q=q)["total"] == n, (q, r.c.get("list", q=q)))
    s = r.c.state()["serial"]
    ok(r.c.post("favourite", k=1, s=s, on=1)["ok"])
    ok(r.c.get("list", g="*")["items"][0]["n"] == "Nākamais")
    ok(not r.c.post("play", k=0, s=s + 1)["ok"], "an old list was taken")
    ok("a, b" not in r.c.log() and "Panor" not in r.c.log() and "127.0.0.1:%d" % r.s.s.server_port not in r.c.log(), "names or addresses in the log")
    r.close()


@case
def keeps_the_list():
    r = Rig()
    r.c.p.kill(); r.c.p.wait()
    r.s.playlist = None                                # the address is dead at the next start
    r.c.start()
    st = r.c.until(lambda: (lambda s: s if s and s["why"] else None)(r.c.state()), 10, "it says nothing")
    ok(st["channels"] == len(NAMES) and "404" in st["why"], st)
    r.close()


@case
def from_usb():
    r = Rig()
    r.c.until(lambda: not r.c.state()["busy"], 5, "busy")
    ok("no USB stick" in r.c.post("usb")["error"])
    d = os.path.join(r.c.root, "UH1")
    os.makedirs(d)
    ok(".m3u8 file" in r.c.post("usb")["error"])
    open(os.path.join(d, "my.M3U8"), "w").write("#EXTM3U\n#EXTINF:0,One\nhttp://x/1\n")
    open(os.path.join(r.c.root, "HDD3", "Qt", "0x0000005C", "data", "app.log"), "a").write("route 81.198.1.22/32 via 10.0.0.1 if 3\n[crash] stack: 6b6579\nversion 0.2.2 took 12.5 ms\n")
    ok(r.c.post("report")["ok"])
    t = open(os.path.join(d, "UpaTV-report.txt")).read()
    ok("route #/32 via # if 3" in t and "6b6579" not in t and "version 0.2.2 took 12.5 ms" in t, t)
    ok("report: version" in t and "http" not in t and str(r.s.s.server_port) not in t, "the report: " + t)
    ok(r.c.post("usb")["ok"] and r.c.state()["channels"] == 1 and r.c.state()["source"] == "")
    r.close()


@case
def plays_on_and_on():                                 # past the place where the times of the stream begin anew
    r = Rig(dump=True)
    r.play("plain")
    r.going(27000, 40)
    p = r.now()
    ok(p["live"] and (p["w"], p["h"]) == (320, 180) and p["sounds"] == ["lav", "rus"] and p["note"] == "", p)
    ok("nothing more to play" not in r.c.log(), r.c.log())
    t = [int(x.split()[1]) for x in open(os.path.join(r.c.dump, "pictures.txt")).read().split("\n")[:-1]]      # the last line may be half written
    ok(len(t) > 25 * 24, "only %d pictures" % len(t))
    s = sorted(t)
    ok(max(b - a for a, b in zip(s, s[1:])) <= 200, "a hole of %d ms in the pictures" % max(b - a for a, b in zip(s, s[1:])))
    r.close()


@case
def other_sound():
    import array
    r = Rig(dump=True)
    r.play("plain")
    r.going()
    ok(r.c.post("sound", n=1)["ok"] and not r.c.post("sound", n=5)["ok"])
    time.sleep(9)
    a = array.array("h", open(os.path.join(r.c.dump, "sound.raw"), "rb").read())[::2]

    def tone(x):
        return sum(1 for i, j in zip(x, x[1:]) if i < 0 <= j) * 48000 / len(x)
    ok(abs(tone(a[24000:48000]) - 440) < 15 and abs(tone(a[-48000:-24000]) - 880) < 25, (tone(a[24000:48000]), tone(a[-48000:-24000])))
    r.c.post("act", what="next"); r.going()
    ok(r.now()["sound"] == 1, "the next channel does not keep the language")
    r.close()


@case
def next_pause_stop():
    r = Rig()
    r.play("plain", g="Good")
    r.going()
    ok(r.now()["count"] == 3)
    r.c.post("act", what="next"); r.c.until(lambda: r.now()["n"] == "moved", 3, "next"); r.going()
    r.c.post("act", what="prev"); r.c.post("act", what="prev"); r.c.until(lambda: r.now()["n"] == "choice", 3, "round"); r.going()
    ok("/live/sd/index.m3u8" not in r.s.asked and "/live/choice/sd/index.m3u8" in r.s.asked, r.s.asked)
    r.c.post("act", what="pause"); time.sleep(.4); a = r.now(); time.sleep(.6)
    ok(a["state"] == "paused" and r.now()["ms"] == a["ms"])
    r.c.post("act", what="toggle"); r.going(a["ms"] + 300)
    r.c.post("test", ours=0); time.sleep(.3); ok(r.now()["state"] == "paused" and r.now()["lost"])
    r.c.post("test", ours=1); r.going()
    ok(r.now()["view"]); r.c.post("test", parked=0); time.sleep(.3); ok(not r.now()["view"], "a picture while driving")
    d = r.now()["drive"]; r.c.post("passenger", drive=d); time.sleep(.2); ok(r.now()["view"], "no picture for a passenger")
    r.c.post("test", parked=1); r.c.post("test", parked=1); r.c.post("test", parked=0); r.c.post("test", parked=0); time.sleep(.2); ok(r.now()["view"], "asked again after a short stop")
    r.c.post("test", parked=1); r.c.post("test", long=1); r.c.post("test", parked=0); time.sleep(.2); ok(not r.now()["view"], "not asked again after a long stop")
    ok(r.now()["drive"] == d + 1, "a long stop makes a new drive"); r.c.post("passenger", drive=d); time.sleep(.2); ok(not r.now()["view"], "an answer from the last drive counts")
    r.c.post("test", parked=1); r.c.post("passenger", drive=d + 1); r.c.post("test", parked=0); time.sleep(.2); ok(not r.now()["view"], "an answer while standing counts")
    r.c.post("set", key="stands", value="0"); time.sleep(.2); ok(r.now()["view"], "asks though the settings say always"); r.c.post("set", key="stands", value="1")
    r.c.post("test", parked=1)
    r.c.post("act", what="stop"); ok(r.c.state()["play"] is None)
    r.close()


@case
def says_why_not():
    r = Rig()
    for n, w in (("refused", "refuses this channel (403)"), ("sealed", "encrypted"), ("half", "encrypted"), ("page", "no list of pieces")):
        r.play(n)
        r.fails(w)
    r.play("h265"); r.going()
    ok("H.265" in r.now()["note"] and r.now()["w"] == 0, r.now())
    r.close()


@case
def over_holes():
    r = Rig()
    r.play("holes"); r.going(9000, 40)
    r.close()


@case
def odd_lists():                                       # wrong lengths, and addresses with dots
    r = Rig()
    r.play("dots"); r.going()
    ok(not [a for a in r.s.asked if ".." in a], r.s.asked)
    r.play("liar"); r.going(12000, 30)
    ok(r.c.post("source", url=r.s.url + "?list")["ok"])
    r.c.until(lambda: not r.c.state()["busy"], 5, "busy"); ok(r.c.state()["why"] == "", r.c.state()["why"])
    r.close()


@case
def takes_only_what_is_good():
    r = Rig()
    for v in ("4294967295", "3", "-1", "x"):
        ok(not r.c.post("set", key="quality", value=v)["ok"], v)
    r.s.playlist = "#EXTM3U\n" + " \n" * 1500000 + "  http://x/1\r\n\thttp://x/2"
    r.c.post("refresh"); r.c.until(lambda: r.c.state()["channels"] == 2, 10, "the list with much space")
    d = os.path.join(r.c.root, "UH1"); os.makedirs(d)
    open(os.path.join(d, "a.m3u"), "w").write("#EXTM3U\n" + "http://x/1\n" * 3)
    r.c.post("source", url=r.s.url + "/slow.m3u"); time.sleep(.6); ok(r.c.post("usb")["ok"])
    time.sleep(3)
    ok(r.c.state()["channels"] == 3, "a late answer took the place of the USB stick's list")
    r.close()


@case
def recording_ends():
    r = Rig()
    r.play("recording"); r.going(); ok(not r.now()["live"])
    r.c.until(lambda: r.c.state()["play"] is None, 15, "it does not end")
    r.close()


def run(f):
    t = time.time()
    try:
        f()
        return "ok    %-20s %4.1f s" % (f.__name__, time.time() - t), True
    except Exception:
        return "FAIL  %s\n%s" % (f.__name__, traceback.format_exc()), False


if __name__ == "__main__":
    pieces(), pieces("h265")
    todo = [c for c in CASES if len(sys.argv) < 2 or c.__name__ in sys.argv[1:]]
    with ThreadPoolExecutor(11) as pool:
        got = list(pool.map(run, todo))
    print("\n".join(g[0] for g in got))
    sys.exit(not all(g[1] for g in got))
