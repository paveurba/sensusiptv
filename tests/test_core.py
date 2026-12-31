"""test_core.py - the core (the PC build) with a stand-in for plex.tv and one for the server. Each case has its own; they run side by side."""
import os
import subprocess
import sys
import time
import traceback
from concurrent.futures import ThreadPoolExecutor

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from core import Core  # noqa: E402
import mock_pms  # noqa: E402
from mock_pms import Pms  # noqa: E402
from mock_tv import KID, MASTER, Tv, server  # noqa: E402

CASES = []


def case(f):
    CASES.append(f)
    return f


class Rig:
    def __init__(self, dump=False, speed=1, login=True, servers=None, more=()):
        self.pms = Pms()
        self.tv = Tv(servers(self) if servers else [server("Home", "srv-1", ("http://127.0.0.1:9", "local"), (self.pms.url, "remote"))])
        self.c = Core(self.tv.url, dump=dump, speed=speed, more=more)
        if login:
            self.login()

    def login(self):
        self.c.phase("login")
        self.c.post("signin")
        self.c.until(lambda: (self.c.state()["signin"] or {}).get("state") == "wait", 6, "no code")
        self.tv.confirm()
        self.c.phase("ready")

    def play(self):
        return self.c.state()["play"] or {}

    def going(self, ms=200, seconds=15):
        self.c.until(lambda: self.play().get("state") == "playing" and self.play()["ms"] >= ms, seconds, "it does not play: %s" % self.play())

    def film(self, n=0):
        return self.pms.lib.of("movie")[n]["ratingKey"]

    def close(self):
        self.c.close()
        self.pms.close()
        self.tv.close()


def ok(cond, why=""):
    if not cond:
        raise AssertionError(why)


@case
def login_and_browse():
    r = Rig()
    try:
        c, s = r.c, r.c.state()
        ok(s["user"] == "Robin" and s["server"] == "Home" and s["way"] == 0, s)
        ok([x["name"] for x in s["libs"]] == ["Films", "Series", "Music"], s["libs"])
        h = c.get("home")["hubs"]
        ok([x["name"] for x in h] == ["Continue Watching", "Recently Added in Films", "Recently Added in Music", "Recently Added in Series"], h)
        l = c.get("list", path="/library/sections/1/all?sort=titleSort", start=2, size=3)
        ok(l["total"] == 12 and [x["n"] for x in l["items"]] == sorted(mock_pms.FILMS)[2:5], l)
        i = c.get("item", id=r.film(1))["item"]
        ok(i["o"] == 16000 and i["score"] == "7.4" and len(i["streams"]) == 4 and '"Red"' in i["cast"], i)
        ok(c.get("item", id=99999)["ok"] is False)
        ok(len(c.get("search", q="slack water")["hubs"][0]["items"]) == 5)
        p = c.raw("/img", u=i["img"], w=120, h=180)
        ok(p[:4] == b"\x89PNG")
        from PIL import Image
        import io
        ok(Image.open(io.BytesIO(p)).convert("RGB").size == (120, 180))
        c.raw("/img", u=i["img"], w=120, h=180)
        ok(sum(a[1].startswith("/photo") for a in r.pms.asked) == 1, "the picture was fetched twice")
        c.post("watched", id=r.film(0), on=1)
        ok(c.get("item", id=r.film(0))["item"]["v"] == 1)
        text = c.log()
        ok(MASTER not in text and "server-token" not in text and "Northern" not in text and "Robin" not in text and "9/" not in text and str(r.pms.http.server_port) not in text, "something private is in the log\n" + text)
        # started again, it is there without asking plex.tv
        c.stop()
        r.tv.down = True
        c.start()
        c.phase("ready")
        ok(c.state()["user"] == "Robin")
        r.tv.down = False
        c.post("signout")
        c.phase("login")
        ok(MASTER not in r.tv.valid and MASTER not in open(c.file("account.txt")).read(), "the token is still there")
    finally:
        r.close()


@case
def idle_connections():
    """Qt opens connections that it does not use: they must not hold up the others"""
    import socket
    r = Rig(login=False)
    try:
        idle = [socket.create_connection(("127.0.0.1", r.c.port)) for _ in range(40)]
        idle[-1].sendall(b"GET /api/st")
        t = time.time()
        for _ in range(20):
            r.c.state()
        ok(time.time() - t < 1.5, "%.1f s for 20 answers" % (time.time() - t))
        idle[-1].sendall(b"ate HTTP/1.1\r\n\r\n")
        idle[-1].settimeout(3)
        ok(idle[-1].recv(20).startswith(b"HTTP/1.1 200"))
        for s in idle:
            s.close()
        r.c.state()
    finally:
        r.close()


@case
def code_runs_out_and_login_is_stopped():
    r = Rig(login=False)
    try:
        c = r.c
        c.phase("login")
        r.tv.expires = 32
        c.post("signin")
        c.until(lambda: (c.state()["signin"] or {}).get("code") == "Q000", 6, "no code")
        c.until(lambda: (c.state()["signin"] or {}).get("code") == "Q001", 36, "no new code after the first ran out")
        c.post("signin/stop")
        c.until(lambda: c.state()["signin"] is None, 3, "it goes on asking")
        r.tv.down = True
        c.post("signin")
        c.until(lambda: (c.state()["signin"] or {}).get("state") == "failed", 40, "no word about the missing connection")
    finally:
        r.close()


@case
def people():
    r = Rig()
    try:
        c = r.c
        c.post("user", id="u-3", pin="0000")
        c.until(lambda: "PIN" in c.state()["pinError"], 5, "a wrong PIN is not told")
        ok(c.state()["user"] == "Robin")
        c.post("user", id="u-3", pin="1234")
        c.until(lambda: c.state()["user"] == "Guest \u00e9" and c.state()["phase"] == "ready", 8, "not switched")
        ok(c.state()["pinError"] == "")
        c.post("user", id="u-2")
        c.until(lambda: c.state()["user"] == "Kid", 8, "not switched")
        c.phase("ready")
        # that one's token runs out: back to the account itself
        r.tv.valid.discard(KID)
        c.post("refresh")
        c.until(lambda: c.state()["user"] == "Robin" and c.state()["phase"] == "ready", 8, "not back")
        r.tv.valid.discard(MASTER)
        c.post("refresh")
        ok("log in again" in c.phase("login")["why"])
    finally:
        r.close()


@case
def servers():
    second = Pms(token="other")
    r = Rig(servers=lambda r: [server("Friend", "srv-2", (second.url, "remote"), owned=False, token="other"), server("Home", "srv-1", (r.pms.url, "relay"))])
    try:
        c = r.c
        s = c.state()
        ok(s["server"] == "Home" and s["way"] == 2, "one's own server comes first: %s" % s["server"])
        c.post("server", id="srv-2")
        c.until(lambda: c.state()["server"] == "Friend" and c.state()["phase"] == "ready", 8, "not changed")
        c.stop()
        c.start()
        ok(c.phase("ready")["server"] == "Friend", "the choice is forgotten")
        second.down = True
        c.post("refresh")
        c.until(lambda: c.state()["server"] == "Home" and c.state()["phase"] == "ready", 20, "it does not take the other one")
        r.pms.down = True
        c.get("home")
        c.phase("offline", 20)
        r.pms.down = False
        c.phase("ready", 25)
    finally:
        second.close()
        r.close()


def sound(c):
    with open(os.path.join(c.dump, "sound.raw"), "rb") as f:
        import array
        a = array.array("h")
        d = f.read()
        a.frombytes(d[:len(d) & ~3])
    return a[0::2]


@case
def film():
    r = Rig(dump=True)
    try:
        c = r.c
        t = time.time()
        ok(c.post("play", id=r.film())["ok"])
        r.going()
        ok(time.time() - t < 3, "too slow to begin")
        c.post("act", what="pause")
        time.sleep(.3)
        a = r.play()["ms"]
        time.sleep(.6)
        ok(r.play()["ms"] == a and r.play()["state"] == "paused")
        c.post("act", what="resume")
        c.post("seek", ms=21000)
        time.sleep(.3)
        r.going(21000)
        ok(r.play()["ms"] < 22500, r.play()["ms"])
        time.sleep(2)
        ok(c.post("stream", subtitle=3)["ok"])
        time.sleep(.3)
        r.going(22500)
        ok(r.pms.streams["subtitle"] == 3 and [x["on"] for x in r.play()["streams"]] == [1, 0, 1, 0], r.play()["streams"])
        c.post("seek", ms=39900)
        c.until(lambda: c.state()["play"] is None, 12, "it does not end")
        time.sleep(.5)
        states = [x[1] for x in r.pms.timeline]
        ok(states[-1] == "stopped" and "paused" in states and "playing" in states, states)
        ok(not r.pms.sessions or len(r.pms.sessions) <= 1, "sessions left open: %d" % len(r.pms.sessions))
        c.stop()
        late = [int(x.split()[2]) - int(x.split()[1]) for x in open(os.path.join(c.dump, "pictures.txt"))]
        ok(len(late) > 100, "%d pictures" % len(late))
        s = subprocess.run(["ffprobe", "-v", "error", "-show_entries", "stream=width,height", "-of", "csv=p=0", os.path.join(c.dump, "pictures.h264")], capture_output=True, text=True)
        ok(s.stdout.strip() == "852,480", s.stdout + s.stderr)
    finally:
        r.close()


@case
def songs_without_a_gap():
    r = Rig(dump=True)
    try:
        c, lib = r.c, r.pms.lib
        al = lib.of("album")[0]["ratingKey"]
        tr = lib.kids[al]
        c.post("play", id=tr[1]["ratingKey"], list="/library/metadata/%s/children" % al)
        r.going()
        ok(r.play()["count"] == 5 and r.play()["at"] == 1)
        c.post("seek", ms=15000)
        time.sleep(.3)
        c.until(lambda: r.play()["at"] == 2 and r.play()["ms"] > 1500, 12, "the next song does not come")
        c.stop()
        s = sound(c)
        loud = [max(abs(x) for x in s[i:i + 240]) > 200 for i in range(0, len(s) - 240, 240)]
        after = loud[loud.index(True) + int(1.5 * 200):]          # the jump is over by then
        quiet = max((len(x) for x in "".join("1" if v else "0" for v in after).split("1")), default=0)
        ok(quiet <= 12, "a gap of %d ms" % (quiet * 5))
        ok(any(x[0] == tr[1]["ratingKey"] and x[1] == "stopped" for x in r.pms.timeline), r.pms.timeline)
    finally:
        r.close()


@case
def queue():
    r = Rig()
    try:
        c, lib = r.c, r.pms.lib
        show = lib.of("show")[0]["ratingKey"]
        c.post("play", id=show)
        r.going()
        q = c.get("queue")
        ok(q["count"] == 8 and q["items"][4]["pi"] == 2, q)
        ok(r.play()["skip"] is None)
        c.post("seek", ms=3000)
        time.sleep(.3)
        r.going(3000)
        ok(r.play()["skip"] == {"what": "intro", "to": 12000}, r.play()["skip"])
        c.post("jump", n=5)
        c.until(lambda: r.play()["at"] == 5 and r.play()["state"] == "playing", 8, "no jump")
        c.post("act", what="prev")
        c.until(lambda: r.play()["at"] == 4 and r.play()["state"] == "playing", 8, "not back")
        c.post("seek", ms=39000)
        c.until(lambda: r.play()["at"] == 5 and r.play()["state"] == "playing", 12, "the next episode does not come by itself")
        c.post("set", key="next", value=0)
        c.post("seek", ms=39000)
        c.until(lambda: c.state()["play"] is None, 12, "it goes on although it shall not")
        c.post("play", id="", list="/playlists/900/items", shuffle=1)
        r.going()
        ok(r.play()["count"] == 8 and r.play()["shuffle"] == 1 and not r.play()["now"]["video"])
        ok(c.post("play", id="99999")["ok"] is False)
        r.pms.refuse = True
        c.post("play", id=r.film())
        c.until(lambda: r.play().get("state") == "failed", 8, "a refusal is not told")
        ok("conversion" in r.play()["why"], r.play()["why"])
    finally:
        r.close()


@case
def on_the_road():
    r = Rig(speed=2)
    try:
        c = r.c
        r.pms.break_every = 3                                  # each third piece breaks off in its middle
        c.post("play", id=r.film())
        r.going(5000, 20)
        ok(r.pms.count >= 3)
        r.pms.break_every = 0
        c.post("seek", ms=20000)
        time.sleep(.3)
        r.going(20000)
        r.pms.forget = set(r.pms.sessions)                     # the server has cleared it away meanwhile
        c.post("seek", ms=8000)
        time.sleep(.3)
        r.going(8000)
        r.pms.down = True                                      # a tunnel
        time.sleep(3)
        r.pms.down = False
        r.going(24000, 40)
        # another source takes the sound, and gives it back
        c.post("test", ours=0)
        time.sleep(.4)
        ok(r.play()["state"] == "paused" and r.play()["lost"])
        c.post("test", ours=1)
        time.sleep(.6)
        ok(r.play()["state"] == "playing")
        c.post("act", what="pause")
        c.post("test", ours=0)
        c.post("test", ours=1)
        time.sleep(.3)
        ok(r.play()["state"] == "paused", "it plays although the user had paused it")
        c.post("act", what="stop")
        c.post("test", parked=0)
        ok(not r.play())
        c.post("test", pictures=0)
        c.post("play", id=r.film())
        ok(r.play()["view"] and r.play()["car"] == "driving", "by default the picture does not ask whether the car stands")
        c.post("set", key="stands", value=1)
        ok(not r.play()["view"])
        c.post("test", parked=1)
        ok(r.play()["view"])
        c.post("act", what="stop")
        c.post("test", pictures=1)
        ok("Music does" in c.post("play", id=r.film())["error"])
    finally:
        r.close()


@case
def film_without_sound():
    r = Rig()
    try:
        r.pms.mute = True
        r.c.post("play", id=r.film())
        r.going(2500)
    finally:
        r.close()


@case
def server_cannot_start():
    r = Rig()
    try:
        for how, starts, note in (("once", 2, ""), ("subs", 3, "Without subtitles"), ("convert", 4, "Without subtitles")):
            r.pms.cannot, r.pms.starts = "", []
            r.c.post("play", id=r.film())
            r.going(300)
            r.c.post("stream", subtitle=next(x["id"] for x in r.play()["streams"] if x["kind"] == 3))
            r.c.until(lambda: any(x["on"] for x in r.play()["streams"] if x["kind"] == 3) and r.play()["state"] == "playing", 8, "the subtitles are not on")
            r.pms.cannot, r.pms.starts = how, []
            r.c.post("play", id=r.film())
            r.going(300)
            ok(len(r.pms.starts) == starts and r.play()["note"].startswith(note) and bool(note) == bool(r.play()["note"]), (how, r.pms.starts, r.play()))
        r.c.post("seek", ms=20000)
        r.going(20100)
        ok(r.play()["note"] and r.c.state()["phase"] == "ready", r.play())
        r.pms.cannot = "all"
        r.c.post("play", id=r.film(1))
        r.c.until(lambda: r.play().get("state") == "failed", 15, "no end to it")
        ok("cannot start converting" in r.play()["why"], r.play())
        r.pms.cannot = ""
        r.c.post("act", what="resume")
        r.going(300)
        ok(not r.play()["note"], r.play())
    finally:
        r.close()


def run(f):
    t = time.time()
    try:
        f()
        return "ok    %s  (%.0f s)" % (f.__name__, time.time() - t)
    except Exception:
        return "FAIL  %s\n%s" % (f.__name__, traceback.format_exc())


if __name__ == "__main__":
    mock_pms.media()
    names = sys.argv[1:]
    with ThreadPoolExecutor(5) as pool:
        out = list(pool.map(run, [f for f in CASES if not names or f.__name__ in names]))
    print("\n".join(out))
    sys.exit(any(x.startswith("FAIL") for x in out))
