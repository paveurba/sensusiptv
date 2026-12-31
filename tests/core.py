"""core.py - runs build/host/plexcore.exe on a stand-in unit for the tests"""
import json
import os
import shutil
import socket
import subprocess
import tempfile
import time
import urllib.parse
import urllib.request

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
EXE = os.path.join(HERE, "build", "host", "plexcore.exe")
APP = os.path.join("HDD3", "Qt", "0x0000005A")


def free_port():
    s = socket.socket()
    s.bind(("127.0.0.1", 0))
    n = s.getsockname()[1]
    s.close()
    return n


class Core:
    def __init__(self, tv, root=None, dump=False, speed=1, more=()):
        self.own = root is None
        self.root = root or tempfile.mkdtemp(prefix="sensusplex-")
        self.tv, self.speed, self.p, self.more = tv, speed, None, list(more)
        app = os.path.join(self.root, APP, "app")
        os.makedirs(app, exist_ok=True)
        shutil.copy(os.path.join(HERE, "content", "cacert.pem"), app)
        self.dump = os.path.join(self.root, "dump") if dump else None
        if dump:
            os.makedirs(self.dump, exist_ok=True)
        self.start()

    def start(self):
        self.port = free_port()
        a = [EXE, "--root", self.root, "--port", str(self.port), "--plextv", self.tv, "--speed", str(self.speed)] + self.more
        if self.dump:
            a += ["--dump", "\\dump"]
        self.p = subprocess.Popen(a, stdout=subprocess.DEVNULL, stderr=subprocess.DEVNULL)
        self.until(lambda: self.state(), 10, "the core does not answer")

    def raw(self, where, post=False, **q):
        u = "http://127.0.0.1:%d%s" % (self.port, where) + ("?" + urllib.parse.urlencode(q) if q else "")
        with urllib.request.urlopen(urllib.request.Request(u, method="POST" if post else "GET"), timeout=40) as r:
            return r.read()

    def get(self, name, **q):
        return json.loads(self.raw("/api/" + name, **q))

    def post(self, name, **q):
        return json.loads(self.raw("/api/" + name, True, **q))

    def state(self):
        try:
            return self.get("state")
        except OSError:
            return None

    def until(self, test, seconds, why):
        end = time.time() + seconds
        while time.time() < end:
            v = test()
            if v:
                return v
            if self.p.poll() is not None:
                raise AssertionError("the core has ended with %#x\n%s" % (self.p.returncode & 0xffffffff, self.log()))
            time.sleep(0.05)
        raise AssertionError(why + "\n" + self.log())

    def phase(self, name, seconds=15):
        return self.until(lambda: (lambda s: s if s and s["phase"] == name else None)(self.state()), seconds, "the phase %s does not come: %s" % (name, self.state()))

    def file(self, name):
        return os.path.join(self.root, APP, "data", name)

    def log(self):
        try:
            with open(self.file("plex.log"), encoding="utf-8", errors="replace") as f:
                return f.read()
        except OSError:
            return ""

    def stop(self):
        if self.p and self.p.poll() is None:
            self.p.kill()
            self.p.wait()

    def close(self):
        self.stop()
        if self.own:
            for _ in range(20):
                shutil.rmtree(self.root, ignore_errors=True)
                if not os.path.exists(self.root):
                    break
                time.sleep(0.1)
