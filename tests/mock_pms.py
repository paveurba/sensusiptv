"""mock_pms.py - a stand-in for a Plex Media Server with an invented library: enough for the tests and the pictures of the README. The films are
made with ffmpeg once (build/media): a test picture, and a tone that is another one for each title."""
import http.server
import io
import json
import os
import re
import subprocess
import threading
import time
import urllib.parse

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MEDIA = os.path.join(HERE, "build", "media")
SEG = {"video": 4, "music": 5}
FILMS = ["Northern Lights", "The Long Harbour", "Paper Lanterns", "Eight Bridges", "A Quiet Engine", "Winter Post", "The Glass Orchard", "Low Tide", "Copper Sky", "Second Platform", "The Map Room", "Evening Ferry"]
ARTISTS = {"The Tin Kites": ["Harbour Songs", "Low Bridges"], "Ada Lindqvist": ["Snowmelt"], "Night Tram": ["Last Stop", "Depot"]}
SHOWS = {"Signal House": 2, "Tidewater": 1, "The Night Desk": 1}
ABOUT = "A lighthouse keeper finds a radio that only plays tomorrow's weather, and has to decide who may know. Over one winter the small harbour town changes around it, first in jokes, then in plans, and in the end in earnest."


def ffmpeg(*a):
    subprocess.run(["ffmpeg", "-v", "error", "-y"] + list(a), check=True)


def media():
    """video: 40 s of 852x480 with two B-pictures, in pieces of 4 s; music: 20 s in pieces of 5 s"""
    done = os.path.join(MEDIA, "done2")
    if os.path.exists(done):
        return
    os.makedirs(MEDIA, exist_ok=True)
    common = ["-c:a", "aac", "-ar", "48000", "-ac", "2", "-b:a", "128k"]
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=852x480:r=25:d=40", "-f", "lavfi", "-i", "sine=440:d=40:r=48000", "-c:v", "libx264", "-preset", "fast", "-profile:v", "high", "-level", "4.0", "-bf", "2", "-b:v", "1200k", "-pix_fmt", "yuv420p",
           "-force_key_frames", "expr:gte(t,n_forced*4)", "-sc_threshold", "0", "-output_ts_offset", "10", *common, "-f", "segment", "-segment_time", "4", "-segment_format", "mpegts", os.path.join(MEDIA, "video%05d.ts"))
    ffmpeg("-f", "lavfi", "-i", "testsrc2=s=852x480:r=25:d=40", "-c:v", "libx264", "-preset", "fast", "-bf", "2", "-b:v", "600k", "-pix_fmt", "yuv420p", "-force_key_frames", "expr:gte(t,n_forced*4)", "-sc_threshold", "0",
           "-f", "segment", "-segment_time", "4", "-segment_format", "mpegts", os.path.join(MEDIA, "mute%05d.ts"))
    ffmpeg("-f", "lavfi", "-i", "sine=660:d=20:r=48000", *common, "-f", "segment", "-segment_time", "5", "-segment_format", "mpegts", os.path.join(MEDIA, "music%05d.ts"))
    open(done, "w").close()


class Library:
    def __init__(self):
        self.all, self.kids, n = {}, {}, 100

        def add(parent=None, **m):
            nonlocal n
            n += 1
            m["ratingKey"], m["key"] = str(n), "/library/metadata/%d" % n + ("/children" if m["type"] in ("show", "season", "artist", "album") else "")
            m["thumb"] = "/library/metadata/%d/thumb/1" % n
            self.all[str(n)] = m
            if parent:
                self.kids.setdefault(parent["ratingKey"], []).append(m)
            return m
        for i, t in enumerate(FILMS):
            m = add(type="movie", title=t, year=2003 + i, duration=40000, sec="1")
            if i == 1:
                m["viewOffset"] = 16000
            if i == 3:
                m["viewCount"] = 1
        for t, seasons in SHOWS.items():
            s = add(type="show", title=t, year=2019, childCount=seasons, leafCount=seasons * 4, viewedLeafCount=1, sec="2")
            for k in range(1, seasons + 1):
                e = add(s, type="season", title="Season %d" % k, index=k, parentTitle=t, leafCount=4, viewedLeafCount=0)
                for j in range(1, 5):
                    add(e, type="episode", title=["The First Call", "Static", "Two Lines Open", "Closing Time"][j - 1], index=j, parentIndex=k, parentTitle=e["title"], grandparentTitle=t, parentRatingKey=e["ratingKey"],
                        grandparentRatingKey=s["ratingKey"], grandparentThumb=s["thumb"], duration=40000, year=2019)
        for a, albums in ARTISTS.items():
            s = add(type="artist", title=a, sec="3")
            for t in albums:
                e = add(s, type="album", title=t, parentTitle=a, year=2011, leafCount=5)
                for j, w in enumerate(["Opening", "Slack Water", "Blue Hour", "Signals", "Home Again"], 1):
                    add(e, type="track", title=w, index=j, parentTitle=t, grandparentTitle=a, parentRatingKey=e["ratingKey"], grandparentRatingKey=s["ratingKey"], parentThumb=e["thumb"], thumb_=1, duration=20000)

    def leaves(self, k):
        return [x for m in self.kids.get(k, []) for x in ([m] if m["ratingKey"] not in self.kids else self.leaves(m["ratingKey"]))]

    def of(self, *types):
        return [m for m in self.all.values() if m["type"] in types]


def picture(key, w, h):
    from PIL import Image, ImageDraw, ImageFont
    n = int(key)
    base = [(30, 60, 92), (120, 58, 44), (36, 92, 78), (92, 58, 110), (140, 104, 38), (52, 66, 84), (128, 44, 78), (58, 98, 52)][n % 8]
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    for y in range(h):
        d.line((0, y, w, y), fill=tuple(int(c * (1.25 - 0.8 * y / h)) for c in base))
    r = int(min(w, h) * .3)
    cx, cy = int(w * (.3 + n % 5 * .1)), int(h * .34)
    d.ellipse((cx - r, cy - r, cx + r, cy + r), fill=tuple(min(255, int(c * 2)) for c in base))
    d.polygon([(0, h), (0, int(h * .7)), (int(w * .4), int(h * .5)), (int(w * .7), int(h * .72)), (w, int(h * .6)), (w, h)], fill=tuple(int(c * .45) for c in base))
    f = io.BytesIO()
    im.save(f, "JPEG", quality=85)
    return f.getvalue()


class Pms:
    def __init__(self, port=0, token="server-token"):
        media()
        self.lib, self.token, self.asked, self.sessions, self.timeline, self.streams = Library(), token, [], {}, [], {"audio": 1, "subtitle": 0}
        self.down = self.delay = self.break_every = self.count = 0
        self.refuse = self.mute = False
        self.cannot, self.starts = "", []         # why it answers 500 to a start: "once", "subs", "convert", "all"
        self.forget = set()                      # sessions that are not known any more
        me = self

        class H(http.server.BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def out(self, body, kind="application/json", status=200):
                if not isinstance(body, bytes):
                    body = body.encode() if isinstance(body, str) else json.dumps({"MediaContainer": body}).encode()
                self.send_response(status)
                self.send_header("Content-Type", kind)
                self.send_header("Content-Length", str(len(body)))
                self.end_headers()
                if me.break_every and kind == "video/mp2t":
                    me.count += 1
                    if me.count % me.break_every == 0:
                        self.wfile.write(body[:len(body) // 2])
                        self.wfile.flush()
                        self.connection.close()
                        self.close_connection = True
                        return
                self.wfile.write(body)

            def many(self, l, q, **more):
                a, n = int(q.get("X-Plex-Container-Start", 0)), int(q.get("X-Plex-Container-Size", 1000))
                self.out(dict(size=len(l[a:a + n]), totalSize=len(l), offset=a, Metadata=l[a:a + n], **more))

            def do(self):
                try:
                    self.serve()
                except (ConnectionError, OSError):
                    self.close_connection = True

            def serve(self):
                u = urllib.parse.urlsplit(self.path)
                q, p, lib = dict(urllib.parse.parse_qsl(u.query)), u.path, me.lib
                me.asked.append((self.command, p, q))
                if me.down:
                    self.close_connection = True
                    self.connection.close()
                    return
                if me.delay:
                    time.sleep(me.delay)
                if self.headers.get("X-Plex-Token") != me.token:
                    return self.out(b"", "text/html", 401)
                if p == "/library/sections":
                    return self.out({"size": 3, "Directory": [{"key": "1", "type": "movie", "title": "Films"}, {"key": "2", "type": "show", "title": "Series"}, {"key": "3", "type": "artist", "title": "Music"}, {"key": "4", "type": "photo", "title": "Photos"}]})
                if p == "/hubs/promoted":
                    ep = lib.of("episode")[1]
                    ep = dict(ep, viewOffset=9000)
                    return self.out({"size": 4, "Hub": [
                        {"title": "Continue Watching", "type": "mixed", "size": 2, "more": False, "key": "/hubs/x", "Metadata": [lib.of("movie")[1], ep]},
                        {"title": "Recently Added in Films", "type": "movie", "size": 12, "more": True, "key": "/library/sections/1/all?sort=addedAt:desc", "Metadata": lib.of("movie")},
                        {"title": "Recently Added in Music", "type": "album", "size": 5, "more": True, "key": "/library/sections/3/all?type=9&sort=addedAt:desc", "Metadata": lib.of("album")},
                        {"title": "Nothing", "type": "clip", "size": 0, "Metadata": []},
                        {"title": "Recently Added in Series", "type": "show", "size": 3, "more": False, "key": "", "Metadata": lib.of("show")}]})
                if p == "/hubs/search":
                    w = q.get("query", "").lower()
                    hit = lambda *t: [m for m in lib.of(*t) if w in m["title"].lower()]
                    return self.out({"Hub": [{"title": n, "type": t, "size": len(hit(t)), "Metadata": hit(t)} for n, t in (("Films", "movie"), ("Series", "show"), ("Episodes", "episode"), ("Artists", "artist"), ("Albums", "album"), ("Songs", "track"))]})
                m = re.fullmatch(r"/library/sections/(\d)/(all|genre|collections)", p)
                if m:
                    if m[2] == "genre":
                        return self.out({"size": 2, "Directory": [{"key": "/library/sections/%s/all?genre=7" % m[1], "fastKey": "/library/sections/%s/all?genre=7" % m[1], "title": g} for g in ("Drama", "Sea stories")]})
                    if m[2] == "collections":
                        return self.out({"size": 0})
                    l = lib.of(*({"1": ["movie"], "2": ["show"], "3": ["album" if q.get("type") == "9" else "artist"]}[m[1]]))
                    if q.get("unwatched"):
                        l = [x for x in l if not x.get("viewCount")]
                    return self.many(sorted(l, key=lambda x: x["title"]) if q.get("sort") == "titleSort" else l[::-1], q, title1="x")
                m = re.fullmatch(r"/library/metadata/(\d+)(?:/(children|allLeaves|thumb/\d+))?", p)
                if m:
                    if m[1] not in lib.all:
                        return self.out(b"", "text/html", 404)
                    if m[2] == "children":
                        return self.many(lib.kids.get(m[1], []), q)
                    if m[2] == "allLeaves":
                        return self.many(lib.leaves(m[1]), q)
                    x = dict(lib.all[m[1]])
                    if x["type"] in ("movie", "episode", "track"):
                        s = me.streams
                        x.update(summary=ABOUT, contentRating="12", audienceRating=7.4, Genre=[{"tag": "Drama"}, {"tag": "Mystery"}], Role=[{"tag": "Ines Vale"}, {"tag": "Tom \"Red\" Okafor"}, {"tag": "Liv Strand"}], Director=[{"tag": "M. Sorel"}],
                                 Marker=[{"type": "intro", "startTimeOffset": 2000, "endTimeOffset": 12000}] if x["type"] == "episode" else [],
                                 Media=[{"videoResolution": "1080", "Part": [{"id": 77, "Stream": [{"id": 9, "streamType": 1}, {"id": 1, "streamType": 2, "displayTitle": "English (AC3 5.1)", "selected": s["audio"] == 1}, {"id": 2, "streamType": 2, "displayTitle": "Svenska (AAC Stereo)", "selected": s["audio"] == 2},
                                                                                                    {"id": 3, "streamType": 3, "displayTitle": "English (SRT)", "selected": s["subtitle"] == 3}, {"id": 4, "streamType": 3, "displayTitle": "Svenska (SRT)", "selected": s["subtitle"] == 4}]}]}])
                    return self.out({"size": 1, "Metadata": [x]})
                if p == "/library/parts/77" and self.command == "PUT":
                    me.streams.update({k: int(q[k + "StreamID"]) for k in ("audio", "subtitle") if k + "StreamID" in q})
                    return self.out(b"")
                if p == "/playlists":
                    return self.out({"size": 1, "totalSize": 1, "Metadata": [{"ratingKey": "900", "key": "/playlists/900/items", "type": "playlist", "title": "For the road", "playlistType": "audio", "leafCount": 8, "composite": "/library/metadata/150/thumb/1"}]})
                if p == "/playlists/900/items":
                    return self.many(lib.of("track")[2:10], q)
                if p == "/photo/:/transcode":
                    m = re.search(r"/metadata/(\d+)/", q["url"])
                    return self.out(picture(m[1], int(q["width"]), int(q["height"])), "image/jpeg")
                if p == "/:/timeline":
                    me.timeline.append((q["ratingKey"], q["state"], int(q["time"])))
                    return self.out({"size": 0})
                m = re.fullmatch(r"/:/(un)?scrobble", p)
                if m:
                    x = lib.all[q["key"]]
                    x.pop("viewOffset", None)
                    x["viewCount"] = 0 if m[1] else 1
                    return self.out(b"")
                m = re.fullmatch(r"/(video|music)/:/transcode/universal/(decision|start.m3u8|stop)", p)
                if m:
                    if self.headers.get("X-Plex-Platform") == "Sensus" and m[2] != "stop":
                        return self.out(b"", "text/html", 400)        # as the real one does with a platform it does not know
                    if m[2] == "decision":
                        return self.out({"generalDecisionCode": 2000 if me.refuse else 1001, "generalDecisionText": "Neither direct play nor conversion is available" if me.refuse else "Conversion OK."})
                    if m[2] == "stop":
                        me.sessions.pop(q["session"], None)
                        return self.out(b"")
                    me.starts.append((q.get("subtitles"), q["directStream"]))
                    if me.cannot == "all" or me.cannot == "once" and len(me.starts) == 1 or me.cannot == "subs" and q.get("subtitles") == "burn" or me.cannot == "convert" and q["directStream"] == "0":
                        return self.out(b"<html>Internal Server Error</html>", "text/html", 500)
                    me.sessions[q["session"]] = dict(q, kind=m[1])
                    return self.out("#EXTM3U\n#EXT-X-STREAM-INF:BANDWIDTH=1500000\nsession/%s/base/index.m3u8\n" % q["session"], "application/vnd.apple.mpegurl")
                m = re.fullmatch(r"/(video|music)/:/transcode/universal/session/(\w+)/base/(index\.m3u8|\d{5}\.ts)", p)
                if m and m[2] in me.sessions and m[2] not in me.forget:
                    n, sec = (10, 4) if m[1] == "video" else (4, 5)
                    if m[3] == "index.m3u8":
                        return self.out("#EXTM3U\n#EXT-X-TARGETDURATION:%d\n" % sec + "".join("#EXTINF:%d.000000,\n%05d.ts\n" % (sec, i) for i in range(n)) + "#EXT-X-ENDLIST\n", "application/vnd.apple.mpegurl")
                    with open(os.path.join(MEDIA, ("mute" if me.mute and m[1] == "video" else m[1]) + m[3]), "rb") as f:
                        return self.out(f.read(), "video/mp2t")
                self.out(b"", "text/html", 404)
            do_GET = do_POST = do_PUT = do_DELETE = do

        self.http = http.server.ThreadingHTTPServer(("127.0.0.1", port), H)
        self.http.handle_error = lambda *a: None      # a core that is stopped breaks its connections off
        self.http.daemon_threads = True
        self.url = "http://127.0.0.1:%d" % self.http.server_port
        threading.Thread(target=self.http.serve_forever, daemon=True).start()

    def close(self):
        self.http.shutdown()
        self.http.server_close()
