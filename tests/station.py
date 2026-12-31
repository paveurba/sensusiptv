"""station.py - a stand-in for a provider: a live channel cut into pieces of two seconds, and what can go wrong with one. Needs ffmpeg."""
import os
import subprocess
import tempfile
import threading
import time
import urllib.parse
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer

N, SEC = 12, 2
_made = {}
_lock = threading.Lock()


def pieces(kind="h264"):
    """N pieces, made once"""
    with _lock:
        if kind not in _made:
            d = tempfile.mkdtemp(prefix="station-")
            t = str(N * SEC)
            a = ["ffmpeg", "-v", "error", "-f", "lavfi", "-i", "testsrc=s=320x180:r=25:d=" + t, "-f", "lavfi", "-i", "sine=440:r=48000:d=" + t, "-f", "lavfi", "-i", "sine=880:r=48000:d=" + t,
                 "-map", "0:v", "-map", "1:a", "-map", "2:a", "-ac", "2", "-metadata:s:a:0", "language=lav", "-metadata:s:a:1", "language=rus"]
            v = ["-c:v", "libx265", "-x265-params", "log-level=none:keyint=50"] if kind == "h265" else ["-c:v", "libx264", "-preset", "ultrafast", "-g", "50", "-bf", "2", "-sc_threshold", "0"]
            subprocess.check_call(a + v + ["-c:a", "aac", "-f", "hls", "-hls_time", str(SEC), "-hls_list_size", "0", "-hls_segment_filename", os.path.join(d, "%d.ts"), os.path.join(d, "x.m3u8")])
            _made[kind] = [open(os.path.join(d, "%d.ts" % i), "rb").read() for i in range(N)]
        return _made[kind]


class Station:
    """/live/<name>/index.m3u8: names say what happens there. The pieces go round and round, so the stream's own times jump back at each end"""

    def __init__(self, playlist=None):
        self.began, self.asked, self.playlist, self.lost = time.time() - 20, [], playlist, set()
        me = self

        class H(BaseHTTPRequestHandler):
            protocol_version = "HTTP/1.1"

            def log_message(self, *a):
                pass

            def do_GET(self):
                me.answer(self)
        self.s = ThreadingHTTPServer(("127.0.0.1", 0), H)
        self.s.daemon_threads = True
        self.url = "http://127.0.0.1:%d" % self.s.server_port
        threading.Thread(target=self.s.serve_forever, daemon=True).start()

    def answer(self, h):
        path = urllib.parse.urlsplit(h.path).path
        self.asked.append(path)
        code, body, more = 404, b"", {}
        p = path.strip("/").split("/")
        name = p[1] if len(p) > 1 else ""
        now = int((time.time() - self.began) / SEC)
        if path == "/slow.m3u":
            time.sleep(2.5)
            code, body = 200, b"#EXTM3U\n#EXTINF:0,Late\nhttp://x/1\n"
        elif path == "/" and self.playlist is not None and "list" in h.path:
            code, body = 200, self.playlist.encode()
        elif path == "/list.m3u" and self.playlist is not None:
            code, body = 200, self.playlist.encode()
        elif p[0] == "moved":
            code, more = 302, {"Location": "/live/%s/index.m3u8?key=1" % name}
        elif name == "refused":
            code = 403
        elif p[0] == "live" and p[-1] == "index.m3u8":
            head = "#EXTM3U\r\n#EXT-X-VERSION:3\r\n#EXT-X-TARGETDURATION:%d\r\n" % SEC
            if name == "choice" and len(p) == 3:
                body = "#EXTM3U\n" + "".join("#EXT-X-STREAM-INF:BANDWIDTH=%d,RESOLUTION=%s\n%s/index.m3u8\n" % x for x in ((9000, "1920x1080", "hd"), (3000, "1024x576", "sd"), (500, "640x360", "low")))
            elif name == "sealed":
                body = head + '#EXT-X-KEY:METHOD=AES-128,URI="k"\n#EXTINF:2,\n0.ts\n'
            elif name == "half":
                body = head + '#EXT-X-KEY:METHOD=AES-128,URI="k"\n#EXTINF:2,\n0.ts\n#EXT-X-KEY:METHOD=NONE\n#EXTINF:2,\n1.ts\n'
            elif name == "recording":
                body = head + "".join("#EXTINF:2.0,\n%d.ts\n" % i for i in range(3)) + "#EXT-X-ENDLIST\n"
            elif name == "page":
                body = "<html>no</html>"
            else:
                body = head + "#EXT-X-MEDIA-SEQUENCE:%d\r\n" % (now - 5) + "".join("#EXTINF:2.000000,\r\n/live/%s/%d.ts?t=a%%20b\r\n" % (name, i) for i in range(now - 5, now + 1))
            if name == "liar":
                body = body.replace("DURATION:2", "DURATION:100000").replace("EXTINF:2.0", "EXTINF:900.0")
            if name == "dots":
                body = body.replace("/live/dots/", "../dots/x/.././")
            code, body = 200, body.encode()
        elif p[0] == "live" and p[-1].endswith(".ts"):
            i = int(p[-1][:-3])
            if name == "holes" and i % 4 == 0:
                code = 404
            else:
                code, body = 200, pieces("h265" if name == "h265" else "h264")[i % N]
        try:
            h.send_response(code)
            for k, v in dict(more, **{"Content-Length": str(len(body))}).items():
                h.send_header(k, v)
            h.end_headers()
            h.wfile.write(body)
        except OSError:
            pass

    def close(self):
        self.s.shutdown()
        self.s.server_close()
