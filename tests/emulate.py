#!/usr/bin/env python3
"""Runs build/pkg/SensusPlex.exe, the very file for the unit, in an ARM emulator, in front of the stand-ins for plex.tv and a server, over real TLS.

  python tests/emulate.py            all stories at once; or one: login, film, film2, film3, own, own2, slow, tooslow, held, greedy, notimes, unordered, music, 30, noqml     [-v]
  needs: build.py package, pip install unicorn cryptography Pillow, ffmpeg

Windows CE, Qt, OpenGL ES, the decoder and the car are stand-ins (after Android Auto+'s, written from what was read out of the unit's files). So
this shows that the program does what it should with them, not that the unit behaves like them. Its time runs only when nothing else does."""
import io
import json
import os
import random
import re
import select
import shutil
import socket
import ssl
import struct
import subprocess
import sys
import threading
import time
import urllib.parse
import urllib.request
import zlib

HERE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(HERE, "tests"))
import mock_pms  # noqa: E402
if len([a for a in sys.argv[1:] if a != "-v"]) == 0:
    mock_pms.media()
    ps = [(n, c, subprocess.Popen([sys.executable, os.path.abspath(__file__), n], env=dict(os.environ, CPU=c), stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, encoding="utf-8", errors="replace"))
          for n, c in (("login", "A15"), ("only443", "A15"), ("lost", "A15"), ("film", "A15"), ("film2", "A15"), ("film3", "A15"), ("own", "A15"), ("own2", "A15"), ("slow", "A15"), ("tooslow", "A9"), ("held", "A15"), ("greedy", "A15"), ("notimes", "A15"), ("unordered", "A15"), ("music", "A15"), ("music", "A9"), ("30", "A9"), ("noqml", "A15"), ("login", "A9"), ("only443", "A9"), ("lost", "A9"), ("own", "A9"), ("own2", "A9"), ("noqml", "A9"))]
    bad = 0
    for n, c, p in ps:
        text = p.communicate(timeout=280)[0]
        print("== %s, %s\n%s" % (n, c, text))
        bad += p.returncode != 0
    sys.exit("FAILED: %d of %d" % (bad, len(ps)) if bad else 0)
from PIL import Image  # noqa: E402
from unicorn import Uc, UcError, UC_ARCH_ARM, UC_HOOK_CODE, UC_MODE_THUMB  # noqa: E402
from unicorn.arm_const import *  # noqa: E402,F403
from mock_pms import Pms  # noqa: E402
from mock_tv import Tv, server  # noqa: E402

STORY = sys.argv[1]
VERBOSE = "-v" in sys.argv
CPU = os.environ.get("CPU", "A15")                       # A9: the processor of an IHU 3.0; A15: of a 3.2
OUT = os.path.join(HERE, "build", "emulate", CPU + "-" + STORY + ("-other" if "PKG" in os.environ else ""))      # PKG: another package than the one just built
UNIT = os.path.join(OUT, "unit")
PKG = os.environ.get("PKG") or os.path.join(HERE, "build", "pkg")
APP = "\\HDD3\\Qt\\0x0000005a\\app\\"
DATA = os.path.join(UNIT, "HDD3", "Qt", "0x0000005a", "data")
STUBS, HEAP, HEAP_SIZE, STACKS, STACK, BACK = 0x70000000, 0x20000000, 0x08000000, 0x60000000, 0x100000, 0x700FFF00
R = [UC_ARM_REG_R0, UC_ARM_REG_R1, UC_ARM_REG_R2, UC_ARM_REG_R3]
NEVER = float("inf")
rnd = random.Random(1)
started = time.time()
shutil.rmtree(OUT, ignore_errors=True)
os.makedirs(os.path.dirname(DATA))
shutil.copytree(PKG, os.path.join(UNIT, "HDD3", "Qt", "0x0000005a", "app"))


# ---- plex.tv and a server, with certificates of a root of our own, which stands in the unit's list in place of the real ones ----
def certificates():
    import datetime
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import rsa
    from cryptography.x509.oid import NameOID
    now_ = datetime.datetime.now(datetime.timezone.utc)
    name = lambda t: x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, t)])
    ca = rsa.generate_private_key(65537, 2048)

    def make(subject, key, hosts=()):
        b = x509.CertificateBuilder().subject_name(name(subject)).issuer_name(name("Test root")).public_key(key.public_key()).serial_number(x509.random_serial_number())
        b = b.not_valid_before(now_ - datetime.timedelta(days=2)).not_valid_after(now_ + datetime.timedelta(days=30)).add_extension(x509.BasicConstraints(ca=not hosts, path_length=None), True)
        if hosts:
            b = b.add_extension(x509.SubjectAlternativeName([x509.DNSName(h) for h in hosts]), False)
        return b.sign(ca, hashes.SHA256()).public_bytes(serialization.Encoding.PEM)
    with open(os.path.join(UNIT, "HDD3", "Qt", "0x0000005a", "app", "cacert.pem"), "wb") as f:
        f.write(make("Test root", ca))
    out = []
    for hosts in (["plex.tv", "*.plex.tv"], ["*." + DIRECT]):
        key = rsa.generate_private_key(65537, 2048)
        p = os.path.join(OUT, "cert%d.pem" % len(out))
        with open(p, "wb") as f:
            f.write(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()) + make("x", key, hosts))
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        c.load_cert_chain(p)
        out.append(c)
    return out


DIRECT = "0123456789abcdef0123456789abcdef.plex.direct"
tls = certificates()
pms = Pms()
pms_port = pms.http.server_port
pms.http.socket = tls[1].wrap_socket(pms.http.socket, server_side=True, do_handshake_on_connect=False)
tv = Tv([server("Home", "srv-1", ("https://127-0-0-1.%s:%d" % (DIRECT, pms_port), "remote"))])
tv_port = tv.http.server_port
tv.http.socket = tls[0].wrap_socket(tv.http.socket, server_side=True, do_handshake_on_connect=False)
uc = Uc(UC_ARCH_ARM, UC_MODE_THUMB)
uc.ctl_set_cpu_model({"A9": UC_CPU_ARM_CORTEX_A9, "A15": UC_CPU_ARM_CORTEX_A15}[CPU])
uc.reg_write(UC_ARM_REG_C1_C0_2, uc.reg_read(UC_ARM_REG_C1_C0_2) | (0xF << 20))
uc.reg_write(UC_ARM_REG_FPEXC, 0x40000000)
u32 = lambda a: struct.unpack("<I", uc.mem_read(a, 4))[0]
i32 = lambda a: struct.unpack("<i", uc.mem_read(a, 4))[0]
s32 = lambda v: v - (1 << 32) if v >> 31 else v
w32 = lambda a, *v: uc.mem_write(a, struct.pack("<%dI" % len(v), *[x & 0xFFFFFFFF for x in v]))


def cstr(a):
    b = b""
    while b"\0" not in b: b += bytes(uc.mem_read(a + len(b), 16))
    return b[:b.index(b"\0")].decode("latin-1")


def wstr(a, n=None):
    out = ""
    while n is None or len(out) < n:
        c = struct.unpack("<H", uc.mem_read(a + 2 * len(out), 2))[0]
        if n is None and not c: break
        out += chr(c)
    return out


wput = lambda a, t: uc.mem_write(a, t.encode("utf-16le") + b"\0\0")

# ---- memory ----
uc.mem_map(HEAP, HEAP_SIZE)
uc.mem_map(STUBS, 0x100000)
uc.mem_map(STACKS, 96 * STACK)
heap_at, sizes, spare = HEAP, {}, {}


def alloc(n):
    global heap_at
    n = max(8, (n + 7) & ~7)
    if spare.get(n):
        a = spare[n].pop(); uc.mem_write(a, b"\0" * n)
    else:
        a, heap_at = heap_at, heap_at + n + 16
        assert heap_at < HEAP + HEAP_SIZE, "out of memory"
        uc.mem_write(a + n, b"\xA5" * 16)                # a fence behind each block
    sizes[a] = n
    return a


def fences():
    return [hex(a) for a, n in sizes.items() if bytes(uc.mem_read(a + n, 16)) != b"\xA5" * 16]


# ---- the program ----
thumb_threads = []                                     # threads begun at Thumb code
exe = open(os.path.join(PKG, "SensusPlex.exe"), "rb").read()
pe = struct.unpack_from("<I", exe, 0x3C)[0]
opt = pe + 24
entry, base = struct.unpack_from("<I", exe, opt + 16)[0], struct.unpack_from("<I", exe, opt + 28)[0]
size = (struct.unpack_from("<I", exe, opt + 56)[0] + 0xFFF) & ~0xFFF
uc.mem_map(base, size)
for i in range(struct.unpack_from("<H", exe, pe + 6)[0]):
    vs, va, rs, ro = struct.unpack_from("<4I", exe, opt + struct.unpack_from("<H", exe, pe + 20)[0] + 40 * i + 8)
    uc.mem_write(base + va, exe[ro:ro + min(rs, vs)])
names, by_name = [], {}


def stub(name):
    if name not in by_name:
        by_name[name] = STUBS + 4 * len(names)
        uc.mem_write(by_name[name], b"\x70\x47\x00\xbf")      # bx lr
        names.append(name)
    return by_name[name] | 1


o = base + struct.unpack_from("<I", exe, opt + 104)[0]
while u32(o + 12):
    ilt, iat, k = base + (u32(o) or u32(o + 16)), base + u32(o + 16), 0
    while u32(ilt + 4 * k):
        n = cstr(base + u32(ilt + 4 * k) + 2)
        w32(iat + 4 * k, alloc(32) if n.startswith("?staticMetaObject") else stub(n))
        k += 1
    o += 20

# ---- threads: one runs until it waits ----
now, stop = 1000.0, None
threads, current, stacks = [], None, list(range(96))


class Thread:
    def __init__(self, fn, args, name, reserved=0):
        self.name, self.wake, self.on, self.then, self.reserved = name, now, None, None, reserved or 0x100000
        self.place = stacks.pop(0)
        self.low = STACKS + STACK * self.place
        self.top = self.low + STACK - 64
        uc.mem_write(self.low, b"\xCD" * (STACK - 64))
        for r in R: uc.reg_write(r, 0)
        for r, a in zip(R, args): uc.reg_write(r, a & 0xFFFFFFFF)
        sp = self.top
        for i, a in enumerate(args[4:]): w32(sp + 4 * i, a)
        uc.reg_write(UC_ARM_REG_SP, sp)
        uc.reg_write(UC_ARM_REG_LR, BACK | 1)
        uc.reg_write(UC_ARM_REG_PC, fn)
        self.ctx, self.pc = uc.context_save(), fn

    def used(self):
        b = bytes(uc.mem_read(self.low, STACK - 64))
        return len(b) - (len(b) - len(b.lstrip(b"\xCD")))


def run(t, result=None):
    global current, stop
    current, stop = t, None
    uc.context_restore(t.ctx)
    if result is not None: uc.reg_write(R[0], result & 0xFFFFFFFF)
    try: uc.emu_start(t.pc, BACK)
    except UcError as e:
        print("CRASH in", t.name, e, "pc %x lr %x sp %x" % tuple(uc.reg_read(r) for r in (UC_ARM_REG_PC, UC_ARM_REG_LR, UC_ARM_REG_SP)))
        raise
    if stop is None:
        t.wake = NEVER
        if t in threads: threads.remove(t); stacks.append(t.place)
        return "ended"
    t.pc = uc.reg_read(UC_ARM_REG_LR)
    t.ctx = uc.context_save()
    return stop


def pause(why, until, on=None, then=None):
    """on: a condition that ends the wait early; then: called at its end, gives what the function returns"""
    global stop
    assert not in_call, "the GUI thread waits in " + why
    stop = why
    current.wake, current.on, current.then = until, on, then
    uc.emu_stop()


in_call = 0


def call(fn, *args):
    """calls a function of the program on the GUI thread, which waits in exec()"""
    global in_call, current
    before, current = current, gui
    uc.context_restore(gui.ctx)
    for r, v in zip(R, args): uc.reg_write(r, v & 0xFFFFFFFF)
    uc.reg_write(UC_ARM_REG_LR, BACK | 1)
    in_call = 1
    uc.emu_start(fn, BACK)
    in_call = 0; current = before
    return uc.reg_read(R[0])


# ---- the stand-ins ----
files, events, next_handle, locks, last_error = {}, {}, 100, {}, 0
props, links, timers, full_asked, drawn, updates, tiles = {}, {}, {}, [], {}, 0, []
layout = (0, 0, 0, 0, 0, 0, 0)
resume, clock_ahead = 0x32F300, 0                      # by the car or not is the lowest byte, as seen in a car; how far the clock has run ahead of the ticks, in s
mutexes = {}
missing = {"libomxr_core.dll"} if CPU == "A9" else set()     # an IHU 3.0 has no such decoder; functions that a GetProcAddress does not find
gl_calls = {}

class Decoder:
    comp, cb, state, ports, buffers, inputs, free_out, waiting, log, want_idle, pictures, opened = 0, 0, 1, {}, {0: [], 1: []}, [], [], [], [], False, 0, 0


class Car:
    listener = hu = crash = qt_handler = 0
    free, crashes, rate, dev = True, 0, 0, 0           # free: the sound is given when asked for
    played, ends, log, urls, registered, cb, refuse_net, dim = bytearray(), 0.0, [], [], None, 0, False, []
    rules = 0


def real(path): return os.path.join(UNIT, *[p for p in path.split("\\") if p])
def arg(i): return uc.reg_read(R[i]) if i < 4 else u32(uc.reg_read(UC_ARM_REG_SP) + 4 * (i - 4))


def handle(v):
    global next_handle
    next_handle += 4
    files[next_handle] = v
    return next_handle


def variant(a): return s32(u32(a + 4)) if u32(a) == 1 else wstr(u32(u32(a + 4)))
def later(fn, *args): pending.append((fn, args))       # on a thread of its own, made when nothing else runs


def omx_state(new):
    Decoder.state = new
    Decoder.log.append(("state", new))
    later(u32(Decoder.cb), Decoder.comp, 0, 0, 0, new, 0)


def find_data(a, d, name):
    p = os.path.join(d, name)
    uc.mem_write(a, b"\0" * 560)
    w32(a, 0x10 if os.path.isdir(p) else 0x80)
    w32(a + 28, 0, os.path.getsize(p))
    for off in (40, 44): pass
    wput(a + FIND_NAME, name)


FIND_NAME = 40                                         # Windows CE has one word more than Windows before the name: dwOID
RESULT = {"y": 1, "c": 2}


def lock_wait(why, h, table, ms=0xFFFFFFFF):
    """a mutex or critical section, for the thread that runs"""
    me = current
    o = table.get(h)
    if o and o[0] is not me:
        assert not in_call, "the window's thread waits in %s for %s" % (why, o[0].name)

        def got():
            o = table.get(h)
            if o: return 258
            table[h] = (me, 1); return 0
        return pause(why, NEVER if ms == 0xFFFFFFFF else now + ms, lambda: not table.get(h), got)
    table[h] = (me, (o[1] if o else 0) + 1)
    uc.reg_write(R[0], 0)


def unlock(h, table):
    o = table[h]
    assert o[0] is current, "a lock is let go by another thread than the one that has it"
    table[h] = (current, o[1] - 1) if o[1] > 1 else None


def sock(h): return files[h]


def sockets(n):
    """the unit's sockets are this PC's; plex.tv and the server's name lead to the stand-ins"""
    global last_error
    if n == "WSAStartup": return 0
    if n == "WSAGetLastError": return last_error
    if n == "socket": s = socket.socket(); s.setblocking(False); return handle(s)
    if n == "ioctlsocket": return 0
    if n == "closesocket":
        s = files.pop(arg(0)); s.close(); return 0
    if n == "bind": sock(arg(0)).bind(("127.0.0.1", 0)); Net.port = sock(arg(0)).getsockname()[1]; Net.asked = struct.unpack(">H", uc.mem_read(arg(1) + 2, 2))[0]; return 0
    if n == "listen": sock(arg(0)).listen(16); return 0
    if n == "accept":
        try: c, _ = sock(arg(0)).accept()
        except BlockingIOError: last_error = 10035; return 0xFFFFFFFF
        c.setblocking(False); return handle(c)
    if n == "connect":
        d = bytes(uc.mem_read(arg(1), 8)); ip, port = socket.inet_ntoa(d[4:8]), struct.unpack(">H", d[2:4])[0]
        assert ip == "127.0.0.1", "it goes to " + ip
        Net.to.append(port)
        name = "plex.tv" if port == 443 else "127-0-0-1." + DIRECT      # the unit's firewall: only what is registered at this moment gets out
        if Car.registered != "https://%s:%d/" % (name, 443 if STORY == "only443" else port): Net.blocked.append(Car.registered); last_error = 10013; return 0xFFFFFFFF
        try: sock(arg(0)).connect((ip, {443: tv_port}.get(port, port))); return 0
        except BlockingIOError: last_error = 10035; return 0xFFFFFFFF
        except OSError as e: last_error = e.winerror or 10061; return 0xFFFFFFFF
    if n == "getsockopt": w32(arg(3), sock(arg(0)).getsockopt(socket.SOL_SOCKET, socket.SO_ERROR)); return 0
    if n == "recv":
        try: d = sock(arg(0)).recv(arg(2)); uc.mem_write(arg(1), d); return len(d)
        except BlockingIOError: last_error = 10035; return 0xFFFFFFFF
        except OSError as e: last_error = e.winerror or 10054; return 0xFFFFFFFF
    if n == "gethostbyname":
        name = cstr(arg(0)); Net.names.add(name)
        if name not in ("plex.tv", "127-0-0-1." + DIRECT): last_error = 11001; return 0
        a = alloc(64); w32(a, arg(0), 0); uc.mem_write(a + 8, struct.pack("<HHI", 2, 4, a + 16)); w32(a + 16, a + 32, 0); uc.mem_write(a + 32, b"\x7f\0\0\1"); return a
    raise SystemExit("not played: " + n)


def send():
    s, d, sent = sock(arg(0)), bytes(uc.mem_read(arg(1), arg(2))), [0]

    def go():
        try: sent[0] += s.send(d[sent[0]:])
        except BlockingIOError: return False
        except OSError: sent[0] = -1; return True
        return sent[0] >= len(d)
    if go(): uc.reg_write(R[0], sent[0] & 0xFFFFFFFF); return
    pause("send", NEVER, go, lambda: sent[0])


def do_select():
    ptr, tv_ = [arg(1), arg(2), arg(3)], arg(4)
    sets = [[u32(p + 4 + 4 * i) for i in range(u32(p))] if p else [] for p in ptr]
    ms = u32(tv_) * 1000 + u32(tv_ + 4) / 1000 if tv_ else NEVER
    state = {}

    def ready():
        real_ = [[files[h] for h in x if h in files] for x in sets]
        if not any(real_): return False
        state["r"] = select.select(*real_, 0)
        return any(state["r"])

    def end():
        total = 0
        for p, hs, good in zip(ptr, sets, state.get("r", ([], [], []))):
            if p:
                hs = [h for h in hs if files.get(h) in good]; total += len(hs); w32(p, len(hs))
                for i, h in enumerate(hs): w32(p + 4 + 4 * i, h)
        return total
    if ready(): uc.reg_write(R[0], end()); return
    pause("select", now + ms, ready, end)


class Net: port, asked, to, names, blocked = None, 0, [], set(), []


SOCK = {"WSAStartup", "WSAGetLastError", "socket", "ioctlsocket", "closesocket", "bind", "listen", "accept", "connect", "getsockopt", "recv", "gethostbyname"}
GL_NAMES = {}


def on_call(_uc, at, _size, _):
    global updates, last_error
    n = names[(at - STUBS) // 4]
    r = 0
    called.add(n)
    if n == "EnterCriticalSection": return lock_wait("a critical section", arg(0), locks)
    if n == "LeaveCriticalSection": return unlock(arg(0), locks)
    if n in SOCK: r = sockets(n)
    elif n == "send": return send()
    elif n == "select": return do_select()
    elif n == "GetTickCount": r = int(now)
    elif n == "LocalAlloc": r = alloc(arg(1))
    elif n == "LocalFree":
        if arg(0): assert arg(0) in sizes, "given back twice, or never taken: %x" % arg(0); spare.setdefault(sizes.pop(arg(0)), []).append(arg(0))
    elif n == "memcpy": uc.mem_write(arg(0), bytes(uc.mem_read(arg(1), arg(2)))); return
    elif n == "Sleep": return pause("Sleep", now + max(1, arg(0)))
    elif n == "CreateEventW": r = handle(None); events[r] = bool(arg(2)); assert not arg(3)
    elif n == "EventModify": events[arg(0)] = arg(1) == 3; r = 1; assert arg(1) in (2, 3)
    elif n == "CreateMutexW": r = handle("mutex"); mutexes[r] = None; last_error = 0
    elif n == "ReleaseMutex": unlock(arg(0), mutexes); r = 1
    elif n == "WaitForSingleObject":
        e, ms = arg(0), arg(1)
        if e in mutexes: return lock_wait("a mutex", e, mutexes, ms)

        def end():
            if events[e]: events[e] = False; return 0
            return 258
        return pause("Wait", NEVER if ms == 0xFFFFFFFF else now + ms, lambda: events[e], end)
    elif n in ("InitializeCriticalSection", "CreateProcessW"): assert n[0] == "I", "it starts another program"
    elif n == "CeGenRandom": uc.mem_write(arg(1), rnd.randbytes(arg(0))); r = 1
    elif n == "GetSystemTime": t = time.gmtime(); uc.mem_write(arg(0), struct.pack("<8H", t.tm_year, t.tm_mon, (t.tm_wday + 1) % 7, t.tm_mday, t.tm_hour, t.tm_min, t.tm_sec, 0))
    elif n == "GetLastError": r = last_error
    elif n == "GlobalMemoryStatus": w32(arg(0), 32, 40, 512 << 20, 300 << 20, 0, 0, 1 << 30, 900 << 20)
    elif n == "GetModuleFileNameW": wput(arg(1), APP + "SensusPlex.exe"); r = len(APP) + 14
    elif n == "OutputDebugStringW": pass
    elif n == "MultiByteToWideChar":
        t = cstr(arg(2)) if arg(3) == 0xFFFFFFFF else bytes(uc.mem_read(arg(2), arg(3))).decode("latin-1")
        t = t.encode("latin-1").decode("utf-8", "replace") + ("\0" if arg(3) == 0xFFFFFFFF else ""); b = t.encode("utf-16le")
        if arg(5) and len(b) // 2 > arg(5): last_error = 122
        else: uc.mem_write(arg(4), b) if arg(5) else None; r = len(b) // 2
    elif n == "WideCharToMultiByte":
        b = wstr(arg(2)).encode() + b"\0" if arg(3) == 0xFFFFFFFF else wstr(arg(2), arg(3)).encode()
        if arg(5) and len(b) > arg(5): last_error = 122
        else: uc.mem_write(arg(4), b) if arg(5) else None; r = len(b)
    # files
    elif n == "CreateFileW":
        w, how, p = arg(1) & 0x40000000, arg(4), real(wstr(arg(0)))
        try: r = handle(open(p, "rb" if not w else "r+b" if how == 4 and os.path.exists(p) else "w+b"))
        except OSError: r, last_error = 0xFFFFFFFF, 2
        if w: written.add(wstr(arg(0)))
    elif n == "ReadFile": d = files[arg(0)].read(arg(2)); uc.mem_write(arg(1), d); w32(arg(3), len(d)); r = 1
    elif n == "WriteFile": d = bytes(uc.mem_read(arg(1), arg(2))); files[arg(0)].write(d); w32(arg(3), len(d)); r = 1
    elif n == "SetFilePointer": files[arg(0)].seek(s32(arg(1)), arg(3)); r = files[arg(0)].tell()
    elif n == "GetFileSize": files[arg(0)].flush() if files[arg(0)].writable() else 0; r = os.fstat(files[arg(0)].fileno()).st_size
    elif n == "FlushFileBuffers": files[arg(0)].flush(); r = 1
    elif n == "CloseHandle":
        f = files.pop(arg(0), None); r = 1
        if hasattr(f, "close"): f.close()
    elif n in ("DeleteFileW", "CreateDirectoryW", "RemoveDirectoryW"):
        written.add(wstr(arg(0)))
        try: (os.remove if n[2] == "l" else os.mkdir if n[0] == "C" else os.rmdir)(real(wstr(arg(0)))); r = 1
        except OSError: last_error = 183 if n[0] == "C" else 2
    elif n == "MoveFileW":
        written.add(wstr(arg(1)))
        try: os.rename(real(wstr(arg(0))), real(wstr(arg(1)))); r = 1
        except OSError: last_error = 183
    elif n == "GetFileAttributesW": p = real(wstr(arg(0))); r = 0xFFFFFFFF if not os.path.exists(p) else 0x10 if os.path.isdir(p) else 0x80
    elif n == "FindFirstFileW":
        d, _, pat = wstr(arg(0)).rpartition("\\")
        d = real(d); pre, _, post = pat.lower().partition("*")
        got = sorted(f for f in os.listdir(d) if f.lower().startswith(pre) and f.lower().endswith(post)) if os.path.isdir(d) else []
        if not got: r, last_error = 0xFFFFFFFF, 18
        else: find_data(arg(1), d, got[0]); r = handle([d, got[1:]])
    elif n == "FindNextFileW":
        d, rest = files[arg(0)]
        if rest: find_data(arg(1), d, rest.pop(0)); r = 1
        else: last_error = 18
    elif n == "FindClose": files.pop(arg(0)); r = 1
    elif n == "wsprintfW":
        f, k, out, i = wstr(arg(1)), 2, "", 0
        while i < len(f):
            if f[i] != "%": out += f[i]; i += 1; continue
            j = i + 1
            while f[j] in "0123456789": j += 1
            out += wstr(arg(k)) if f[j] == "s" else ("%" + f[i + 1:j + 1]) % arg(k); k += 1; i = j + 1
        wput(arg(0), out); r = len(out)
    elif n == "CreateThread":
        if arg(2) & 3: thumb_threads.append(hex(arg(2)))
        r = handle(None); born.append((arg(2), arg(3), arg(1))); w32(arg(5), 0x500 + len(all_threads) + len(born)) if arg(5) else None
    elif n == "CeSetThreadPriority": r = 1; assert 200 <= arg(1) <= 255, arg(1)
    elif n == "AddVectoredExceptionHandler": Car.crash = arg(1); r = 1
    elif n == "LoadLibraryW": name = wstr(arg(0)); r = 0 if name in missing else handle(name); last_error = 126 if not r else 0
    elif n == "GetProcAddressW": name = wstr(arg(1)); r = 0 if name in missing else stub(name)
    # the decoder
    elif n in ("OMX_Init", "OMX_Deinit", "OMXR_SetLogMode"): pass
    elif n == "OMX_FreeHandle": Decoder.log.append(("freed", Decoder.state, sum(len(b) for b in Decoder.buffers.values()))); Decoder.comp = 0
    elif n == "OMX_GetHandle":
        assert cstr(arg(1)) == "OMX.RENESAS.VIDEO.DECODER.H264" and not Decoder.comp
        c = Decoder.comp = alloc(0x80); Decoder.opened += 1; Decoder.cb = arg(3); Decoder.state = 1; Decoder.inputs = []; Decoder.free_out = []; Decoder.waiting = []; Decoder.buffers = {0: [], 1: []}
        Decoder.ports = {0: [0x60, 0, 0, 0, 4, 2, 0x80000] + [0] * 17, 1: [0x60, 0, 1, 1, 6, 4, 1 << 20] + [0] * 17}
        for off, f in ((0x14, "omx.command"), (0x18, "omx.get"), (0x1C, "omx.set"), (0x38, "omx.allocate"), (0x3C, "omx.free"), (0x40, "omx.empty"), (0x44, "omx.fill")): w32(c + off, stub(f))
        w32(arg(0), c)
    elif n == "omx.command": assert arg(1) == 0, arg(1); omx_state(arg(2)) if arg(2) != 2 or Decoder.state == 3 else setattr(Decoder, "want_idle", True)
    elif n in ("omx.get", "omx.set"):
        what, a = arg(1), arg(2)
        if what == 0x01000004: assert u32(a) == 16; w32(a + 8, 2, 0)
        elif what == 0x02000001:
            assert u32(a) == 0x60
            p = Decoder.ports[u32(a + 8)]
            if n == "omx.get": w32(a, *p)
            else:
                p[:] = struct.unpack("<24I", uc.mem_read(a, 96))
                if p[2]: p[6] = p[14] * p[15] * 3 // 2
    elif n == "omx.allocate":
        port, room = arg(2), arg(4)
        b = alloc(0x4C); data = alloc(room); w32(b, 0x4C, 0, data, room); w32(arg(1), b); Decoder.buffers[port].append(b)
        if Decoder.want_idle and all(len(Decoder.buffers[p]) >= Decoder.ports[p][4] for p in (0, 1)): Decoder.want_idle = False; omx_state(2)
    elif n == "omx.free":
        assert Decoder.state == 1, "buffers freed in state %d" % Decoder.state
        b = arg(2); Decoder.buffers[arg(1)].remove(b)
        for a in (u32(b + 8), b): spare.setdefault(sizes.pop(a), []).append(a)
    elif n == "omx.fill": assert u32(arg(1) + 0x10) == 0 and Decoder.state == 3, "fill in state %d" % Decoder.state; Decoder.free_out.append(arg(1)); decode()
    elif n == "omx.empty":
        b = arg(1); assert Decoder.state == 3
        Decoder.inputs.append((bytes(uc.mem_read(u32(b + 8), u32(b + 0x10))), u32(b + 0x38) | u32(b + 0x3C) << 32, u32(b + 0x40), b)); decode()
    # Qt
    elif n == "?fromWCharArray@QString@@SA?AV1@PBGH@Z": t = wstr(arg(1), arg(2)); a = alloc(2 * len(t) + 2); wput(a, t); w32(arg(0), a); r = arg(0)
    elif n.startswith("?utf16@"): r = u32(arg(0))
    elif n.startswith("?qInstallMessageHandler"): Car.qt_handler = arg(0)
    elif n.startswith("?fromLocalFile"): w32(arg(0), u32(arg(1))); r = arg(0)
    elif n.startswith("?setSource"): sources.append(wstr(u32(arg(1))))
    elif n == "??0QVariant@@QAA@H@Z": w32(arg(0), 1, arg(1)); r = arg(0)
    elif n.startswith("?setProperty"): props[cstr(arg(1))] = variant(arg(2)); r = 1
    elif n.startswith("?rootObject"): r = 0 if STORY == "noqml" and sources[-1].endswith("main.qml") else 0x7000F000
    elif n.startswith("?connect@"): links[cstr(arg(2))[1:]] = (arg(3), cstr(arg(4))[1:], arg(5)); w32(arg(0), 1); r = arg(0)
    elif n.startswith("?startTimer"): timers[len(timers) + 1] = [arg(1), now + arg(1), arg(0)]; r = len(timers)
    elif n.startswith("?killTimer"): timers[arg(1)][1] = NEVER
    elif n.startswith("?timerId"): r = u32(arg(0))
    elif n.startswith("?update@"): updates += 1
    elif n.startswith("?exec@"): return pause("exec", NEVER, lambda: leaving[0], lambda: 0)
    elif n.startswith(("?show@", "?hide@")): told.append(n[1:5])
    elif n == "?getWidgetAttribute@QIVIBuiltInSystemUI@@QBA?AUSystemUI_LayoutInfo@@XZ": w32(arg(1), *layout); r = arg(1)
    elif n.startswith("?requestFullScreenView"): told.append("full")
    elif n.startswith("?requestGetStartUp"): w32(arg(1), resume, 0, 0, 0); r = arg(1)
    elif n.startswith("?registerApp"): tiles.append(wstr(u32(arg(1))))
    elif n.startswith("?report") and "QIVI" in n: told.append(n[1:n.index("@")])
    elif n.startswith("?type@QEvent"): r = u32(arg(0))
    elif n.startswith("?key@QKeyEvent"): r = u32(arg(0) + 4)
    elif n.startswith("gl"):
        if n in ("glGetShaderiv", "glGetProgramiv"): w32(arg(2), 1)
        elif n == "glGetIntegerv": w32(arg(1), *((0, 0, 768, 1024) if arg(0) == 0x0BA2 else (4,) if arg(0) == 0x0CF5 else (7,)))
        elif n == "glGetVertexAttribiv": w32(arg(2), 0)
        elif n in ("glCreateShader", "glCreateProgram"): r = 5
        elif n == "glGetUniformLocation": r = RESULT[cstr(arg(1))]
        elif n == "glGenTextures": w32(arg(1), 11, 12)
        elif n == "glBindTexture": drawn["bound"] = arg(1)
        elif n in ("glTexImage2D", "glTexSubImage2D"):
            w, h, d = (arg(3), arg(4), arg(8)) if n == "glTexImage2D" else (arg(4), arg(5), arg(8))
            y = drawn["bound"] == 11
            t = Own.which(y, bytes(uc.mem_read(d, w * h * (1 if y else 2)))) if Own.on else struct.unpack("<Q", uc.mem_read(d, 8))[0]
            if y: seen.append((now, t, w, h))
            else: uv.append(t)
        elif n == "glViewport": drawn["last"] = tuple(arg(i) for i in range(4))
        elif n == "glDrawArrays": drawn["at"] = drawn["last"]; drawn["n"] = drawn.get("n", 0) + 1
    # sound: played at the speed of the clock
    elif n == "waveOutOpen": w32(arg(0), 77); f = struct.unpack("<HHI", uc.mem_read(arg(2), 8)); Car.rate, Car.dev = f[2], arg(1); Car.log.append("open")
    elif n in ("waveOutPrepareHeader", "waveOutUnprepareHeader"): pass
    elif n == "waveOutReset": wave_done.clear()
    elif n == "waveOutWrite":
        a, length = u32(arg(1)), u32(arg(1) + 4)
        if Car.ends < now: gaps.append((now, now - Car.ends))
        Car.played += bytes(uc.mem_read(a, length)); Car.ends = max(Car.ends, now) + length / 4 / Car.rate * 1000
        wave_done.append((Car.ends, arg(1)))
    elif n == "waveOutClose": Car.log.append("close")
    # the car
    elif n == "?GetInstance@QVICIFStreamCore@@SAPAV1@XZ": r = 0x7000F200
    elif n.startswith("?GetInstance@QVICIFQexecIdManager"): r = 0x7000F200
    elif n.startswith("?GetQexecId@"): r = 4
    elif n.startswith("?SetOnEventCallback@QVICIFStreamCore"): assert current is gui; Car.cb = arg(1); r = 1
    elif n.startswith("?SetOffEventCallback@QVICIFStreamCore"): r = 1
    elif n.startswith("?RequestStreamConnection"): t = arg(1); Car.url = bytes(uc.mem_read(u32(t), u32(t + 4))).decode(); Car.urls.append(Car.url); assert (arg(2), arg(3)) == (1, 0); r = 1
    elif n.startswith("?RequestStreamControl"): Car.registered = None if arg(1) else Car.url; r = 1
    elif n == "?Initialize@QVICIFBuiltInDIM@@QAAXXZ": pass
    elif n.startswith("?RequestSetNowPlayingInfo@QVICIFBuiltInDIM"):
        s = []
        for i in range(1, 6): t = arg(i); assert u32(t), "the unit refuses an address of 0"; k = u32(t + 4); b = bytes(uc.mem_read(u32(t), k or 1)); assert b.find(0) == len(b) - 1, b; s.append(b[:-1].decode())
        Car.dim.append((s[:4], Image.open(real(s[4])).size if s[4] else None)); r = 1
    elif n.startswith("?GetInstance@QVICIF"): r = 0x7000F100
    elif n.startswith("?SetOnEventCallback@QVICIFResourceStat"): Car.listener = arg(1); r = 1
    elif n.startswith("?AddEventCallback@QVICIFHUInfo"): Car.hu = arg(1); r = 1
    elif n == "FwpmEngineOpen0": assert u32(arg(3) + 24) == 1, "not a dynamic session"; w32(arg(4), 0x6000)
    elif n in ("FwpmSubLayerAdd0", "FwpmFilterAdd0"): Car.rules += n[4] == "F"
    elif n.startswith("?RequestAudioOutputE"):           # it asks the listener, on the same thread, before it returns
        uc.reg_write(R[0], Car.listener); uc.reg_write(R[1], int(Car.free)); uc.reg_write(UC_ARM_REG_PC, u32(u32(Car.listener) + 4 * 4))
        return
    elif n.startswith("?GetWaveDeviceId"): w32(arg(2), 5 if arg(1) == 4 else 20); r = 1
    elif n.startswith("?RequestSetMuteStatus"): r = 1
    elif n.startswith("?ReportStoppedOut"): Car.log.append("stopped"); r = 1
    elif n.startswith("?GetAudioPriority"): r = 0
    elif n.startswith(("??0", "??1")): r = arg(0)
    elif not n.startswith("?"): unknown.add(n)
    uc.reg_write(R[0], r & 0xFFFFFFFF)


born, wave_done, pending, called, written, unknown, seen, uv, gaps, told, sources = [], [], [], set(), set(), set(), [], [], [], [], []
leaving, outs = [False], []
uc.hook_add(UC_HOOK_CODE, on_call, begin=STUBS, end=STUBS + 0xEFFF)


def decode():
    """whole pictures in the order of the stream; out in the order in which they are shown, once three are known (two B-pictures at most), each with
    its time, which is also written into its first points"""
    while Decoder.inputs and (STORY == "greedy" or len(Decoder.waiting) < 6):      # a real one holds so many; "greedy" takes in all it is given
        end = next((i for i, x in enumerate(Decoder.inputs) if x[2] & 0x10), None)
        if end is None: break
        done, Decoder.inputs = Decoder.inputs[:end + 1], Decoder.inputs[end + 1:]
        for *_, b in done: later(u32(Decoder.cb + 4), Decoder.comp, 0, b)
        d = b"".join(x[0] for x in done); assert d[:4] == b"\0\0\0\1" or d[:3] == b"\0\0\1", d[:8]
        Decoder.pictures += 1
        Decoder.waiting.append(done[0][1])
    while len(Decoder.waiting) > 3 and Decoder.free_out:
        ts = Decoder.waiting[0] if STORY == "unordered" else min(Decoder.waiting); Decoder.waiting.remove(ts)
        b, p = Decoder.free_out.pop(0), Decoder.ports[1]
        mark = struct.pack("<Q", ts); outs.append((now, ts))
        uc.mem_write(u32(b + 8), mark); uc.mem_write(u32(b + 8) + p[14] * p[15], mark)
        w32(b + 0x10, p[14] * p[15] * 3 // 2); w32(b + 0x38, *((0, 0) if STORY == "notimes" else (ts & 0xFFFFFFFF, ts >> 32))); w32(b + 0x40, 0x10)
        later(u32(Decoder.cb + 8), Decoder.comp, 0, b)
        if STORY != "greedy" and Decoder.inputs: decode()


def slot_id(receiver, name):
    meta = call(u32(u32(receiver)), receiver)
    strings, data = u32(meta + 4), u32(meta + 8)
    text = lambda i: bytes(uc.mem_read(strings + 16 * i + i32(strings + 16 * i + 12), i32(strings + 16 * i + 4))).decode()
    count, at = u32(data + 16), u32(data + 20)
    for i in range(count):
        if text(u32(data + 4 * (at + 5 * i))) + "()" == name: return i, u32(meta + 12)
    raise SystemExit("no slot " + name)


ids, all_threads, fails, TIMER_EVENT, SCRATCH = {}, [], [], 6, alloc(256)


def emit(signal, *values):
    receiver, slot, _how = links[signal]
    if signal not in ids: ids[signal] = slot_id(receiver, slot)
    w32(SCRATCH, 0, *[SCRATCH + 64 + 4 * i for i in range(len(values))])
    if values: w32(SCRATCH + 64, *values)
    call(ids[signal][1], receiver, 0, ids[signal][0], SCRATCH)


def advance(ms, until_=None):
    """lets the unit run for this long, or until something is so"""
    global now, updates
    end = now + ms
    while True:
        if until_ and until_(): return True
        while pending: threads.append(Thread(*pending.pop(0), "callback"))
        while born:
            fn, a, reserve = born.pop(0)
            t = Thread(fn, (a,), "thread %d" % len(all_threads), reserve); threads.append(t); all_threads.append(t)
        for x in [x for x in wave_done if x[0] <= now]: wave_done.remove(x); w32(x[1] + 16, u32(x[1] + 16) | 1)
        ran = False
        for t in list(threads):
            if t.wake <= now or (t.on and t.on()):
                then, t.on, t.then = t.then, None, None
                run(t, then() if then else None); ran = True
        if gui in threads or not leaving[0]:
            for i, t in list(timers.items()):
                if t[1] <= now: t[1] = now + t[0]; w32(SCRATCH + 128, i); call(u32(u32(t[2]) + 4 * TIMER_EVENT), t[2], SCRATCH + 128)
            if updates: updates = 0; emit("afterRendering()"); emit("frameSwapped()")
        if Car.registered and Car.cb and Car.answered != Car.registered:
            Car.answered = Car.registered; Car.answers += 1
        if ran and any(t.wake <= now or (t.on and t.on()) for t in threads) or born or pending: continue
        if now >= end: return bool(until_ and until_())
        soon = [end] + [t.wake for t in threads if t.wake > now] + [t[1] for t in timers.values() if t[1] > now] + [x[0] for x in wave_done]
        if not ran: time.sleep(0.0004)                  # the stand-ins need the computer too
        now = max(now + .01, min(min(soon), now + 1.5))


Car.answered, Car.answers = None, 0


def place(state):
    global layout
    layout = {2: (0, 0, 0, 0, 0, 0, 2), 3: (8, 320, 748, 576, 8, 499, 3), 4: (10, 56, 748, 856, 10, 56, 4)}[state]
    emit("notifyWillSetWidgetState()"); advance(100); emit("notifyDidSetWidgetState()")


def key(code):
    shell = links["frameSwapped()"][0]
    for kind in (6, 7): w32(SCRATCH + 192, kind, code); r = call(u32(u32(shell) + 4 * 5), shell, 0x7000F000, SCRATCH + 192) & 0xFF
    return r


def tell(who, slot, *a): call(u32(u32(who) + 4 * slot), who, *a)


def api(method, where, wait_=30000, raw=False, **q):
    """asks as the QML does, from outside, while the unit runs on"""
    out = []

    def ask():
        try:
            u = "http://127.0.0.1:%d%s?%s" % (Net.port, where if where[0] == "/" else "/api/" + where, urllib.parse.urlencode(q))
            with urllib.request.urlopen(urllib.request.Request(u, method=method), timeout=60) as r: b = r.read(); out.append(b if raw else json.loads(b))
        except Exception as e: out.append(e)
    threading.Thread(target=ask, daemon=True).start()
    advance(wait_, lambda: out)
    assert out, "no answer to " + where
    if isinstance(out[0], Exception): raise out[0]
    return out[0]


def state(): return api("GET", "state")


def until(what, ms=20000):
    end = now + ms
    while True:
        s = state()
        if what(s): return s
        if now > end: return None
        advance(150)


def the_log(): return open(os.path.join(DATA, "plex.log"), encoding="utf-8", errors="replace").read()


def check(what, ok, detail=""):
    print(("ok    " if ok else "FAIL  ") + what + ("" if ok else "  -> %s" % str(detail)[:900]), flush=True)
    if not ok: fails.append(what)


def start():
    global layout, gui
    layout = (8, 320, 748, 576, 8, 499, 3)
    cmd = alloc(256); wput(cmd, '0x00000004 0x0000005a "" "" 0:3:1:0:0x0a:2')
    gui = Thread(base + entry, (1, 0, cmd), "GUI"); all_threads.append(gui); threads.append(gui)
    ok = advance(20000, lambda: stop == "exec" and current is gui or gui.wake == NEVER)
    check("it starts and reaches the event loop", ok, the_log()[-900:])
    advance(3000)
    check("place on the home screen", [props.get(k) for k in ("safeX", "safeY", "safeWidth", "safeHeight", "touchY", "layoutState")] == [8, 320, 748, 576, 499, 3], props)
    check("the core listens at the port the QML asks", Net.asked == 47200, Net.asked)


def login():
    s = until(lambda s: s["phase"] == "login"); check("nobody is logged in", s is not None, the_log()[-900:])
    t = now; api("POST", "signin"); s = until(lambda s: (s["signin"] or {}).get("state") == "wait", 30000)
    check("a code from plex.tv, over the program's own TLS on the %s, after %d ms" % (CPU, now - t), s is not None and len(s["signin"]["code"]) == 4 and "1" in s["signin"]["qr"], (state(), the_log()[-1200:]))
    tv.confirm(); s = until(lambda s: s["phase"] == "ready", 40000)
    check("logged in and connected to the server", s is not None and s["server"] == "Home" and len(s["libs"]) == 3, (state(), the_log()[-1500:]))
    check("both addresses were registered with the unit first", {"https://plex.tv/", "https://127-0-0-1.%s:%d/" % (DIRECT, pms_port)} <= {u.replace(":443/", "/") for u in Car.urls}, Car.urls)


def story_login():
    start(); login()
    h = api("GET", "home")["hubs"]; check("the home page's rows", [x["name"] for x in h][:2] == ["Continue Watching", "Recently Added in Films"], h)
    l = api("GET", "list", path="/library/sections/1/all?sort=titleSort", start=0, size=60); check("a library", l["total"] == 12 and l["items"][0]["n"] == "A Quiet Engine", l)
    p = api("GET", "/img", raw=True, u=l["items"][0]["img"], w=160, h=240); im = Image.open(io.BytesIO(p)).convert("RGB")
    want = Image.open(io.BytesIO(mock_pms.picture(l["items"][0]["k"], 160, 240))).convert("RGB")
    check("a cover, decoded on the ARM and made a PNG", im.size == (160, 240) and max(abs(a - b) for x, y in ((80, 80), (20, 230), (150, 10)) for a, b in zip(im.getpixel((x, y)), want.getpixel((x, y)))) < 12, im.size)
    check("search", api("GET", "search", q="low tide")["hubs"][0]["items"][0]["n"] == "Low Tide")
    told.clear(); emit("fullScreenAsked()"); check("full screen is asked for by the button", told == ["full"], told)
    place(4); check("full screen", (props["safeY"], props["safeHeight"], props["layoutState"]) == (56, 856, 4), props)
    place(2); advance(300); check("collapsed: hidden, the tile has the app's name", "hide" in told and tiles[-1] == "Plex", (told, tiles[-2:]))
    place(3); api("POST", "signout"); s = until(lambda s: s["phase"] == "login"); check("logged out, and the login is gone from the unit", s is not None and "server-token" not in open(os.path.join(DATA, "account.txt")).read())
    t = the_log(); check("nothing private in the log", not any(w in t for w in ("server-token", DIRECT, "Robin", "Quiet", "Home\"")), t[-1500:])


def story_only443():
    """a unit that lets an app out only when port 443 is registered, whatever port the server has"""
    start(); login(); check("the server's own port was blocked, then it was registered at 443", Net.blocked == ["https://127-0-0-1.%s:%d/" % (DIRECT, pms_port)] and Car.registered.endswith(DIRECT + ":443/"), (Net.blocked, Car.urls))
    check("and that is remembered", api("GET", "home")["hubs"] and len(Net.blocked) == 1, Net.blocked)


def story_lost():
    """the registration is given back when nothing is connected, and made anew when the unit has dropped it without a word"""
    start(); login(); api("GET", "home"); n = len(Car.urls); advance(3000)
    check("no needless registrations", len(Car.urls) == n and not Net.blocked, (Car.urls, Net.blocked))
    advance(40000); check("nothing is connected for a while: it is given back", Car.registered is None and len(Car.urls) == n, (Car.registered, Car.urls[n:]))
    h = api("GET", "list", path="/library/sections/1/all?sort=titleSort", start=0, size=5); check("the next request registers anew", h["total"] == 12 and len(Car.urls) == n + 1 and not Net.blocked, (h, Car.urls[n:], Net.blocked))
    advance(23000, lambda: False); Car.registered = Car.registered and "gone"; b = len(Net.blocked)
    api("POST", "play", id=pms.lib.of("track")[0]["ratingKey"], list=""); s = until(lambda s: s["play"] and s["play"]["ms"] > 500, 30000)
    check("dropped by the unit: made anew, and the song plays", s is not None and state()["phase"] == "ready", (state(), Net.blocked[b:], the_log()[-1500:]))
    Car.registered = "gone"; api("POST", "act", what="stop"); s = api("GET", "search", q="low tide"); check("and once more, in the middle of it", s["hubs"][0]["items"][0]["n"] == "Low Tide", s)


class Own:
    """the app's own decoder: it really runs here, but the emulator's clock stands still while it does, so each picture is given a cost"""
    on, cost, n, made = False, 20, 0, None

    @classmethod
    def begin(cls, cost):
        cls.on, cls.cost = True, cost
        m = re.search(r"\sown_quick\s+([0-9a-f]{8,16})\s", open(os.path.join(HERE, "build", "ihu", "SensusPlex.map")).read()); at = int(m[1], 16) & ~1

        def works(*_): cls.n += 1; pause("decoding", now + cls.cost)      # called before each picture
        uc.hook_add(UC_HOOK_CODE, works, begin=at, end=at)
        ts = sorted(f for f in os.listdir(mock_pms.MEDIA) if f.startswith("video")); cls.made = {}
        raw = subprocess.run(["ffmpeg", "-v", "error", "-i", "concat:" + "|".join(ts), "-map", "0:v", "-f", "rawvideo", "-pix_fmt", "nv12", "-"], cwd=mock_pms.MEDIA, check=True, capture_output=True).stdout
        for i in range(len(raw) // 613440): a = 613440 * i; cls.made[zlib.crc32(raw[a:a + 408960])] = cls.made[zlib.crc32(raw[a + 408960:a + 613440])] = i * 40000

    @classmethod
    def which(cls, y, b): return cls.made.get(zlib.crc32(b), -1)      # the time of the picture that ffmpeg makes the same, bit for bit; -1: there is none


def film(own=0):
    """up to where the picture is there. own: the app's own decoder, with so many ms for a picture; 0: the car's"""
    if own: Own.begin(own)
    start(); login(); place(4)
    if not own: api("POST", "set", key="decoder", value=2)
    k = pms.lib.of("movie")[0]["ratingKey"]
    api("POST", "play", id=k, list="", ms=0); emit("picture(int,int,int,int)", 10, 140, 748, 421)
    s = until(lambda s: s["play"] and s["play"]["state"] == "playing" and s["play"]["ms"] > 600, 30000)
    check("a film starts", s is not None, (state()["play"], the_log()[-2500:]))
    advance(6000, lambda: len(seen) > 5)
    check("the picture comes though the car has not said anything", len(seen) > 5 and state()["play"]["car"] == "unknown", (state()["play"], the_log()[-2500:]))
    check("at its place on the screen", drawn.get("at") == (10, 1024 - 140 - 421, 748, 421), drawn)
    return k


def story_film(own=0):
    film(own)
    seen.clear(); uv.clear(); n = len(Car.played); t0 = now; advance(6000)
    ts = [x[1] for x in seen]
    check("25 pictures a second, in their order, brightness and colour of the same one: %d in %d ms" % (len(ts), now - t0), len(ts) >= .97 * (now - t0) / 40 and ts == sorted(set(ts)) and uv == ts, (len(ts), ts[:20], uv[:20]))
    check("textures of the film's size", {x[2:] for x in seen} == {(852, 480)}, {x[2:] for x in seen})
    step = sorted(b - a for a, b in zip(ts, ts[1:])); check("no picture left out", step[-1] <= step[0] + 2 if step else False, [(int(seen[i][0] - t0), seen[i][1] // 1000 % 4000000, [int(o[0] - t0) for o in outs if o[1] == seen[i][1]], int(seen[i + 1][0] - t0)) for i in range(len(ts) - 1) if ts[i + 1] - ts[i] > step[0] + 2])
    d = [seen[i][0] - seen[0][0] - (seen[i][1] - seen[0][1]) / (1 if step[len(step) // 2] < 1000 else 1000) for i in range(len(seen))]
    check("they keep step with the sound: %d to %d ms" % (min(d), max(d)), max(d) - min(d) <= 45, (min(d), max(d)))
    check("the sound does not run dry", len(gaps) <= 1, gaps)
    tell(Car.hu, 2, 3, 1); advance(300); a = len(seen); advance(1000); check("it drives, and the settings do not ask for standing: the picture goes on", len(seen) > a + 20 and state()["play"]["car"] == "driving", len(seen) - a)
    api("POST", "set", key="stands", value=1); advance(300); a = len(seen); s = state()["play"]; b = s["ms"]; advance(2000); s = state()["play"]
    check("it drives: no picture, the sound goes on", len(seen) == a and s["car"] == "driving" and s["state"] == "playing" and s["ms"] - b > 1500, (len(seen) - a, s))
    tell(Car.hu, 2, 0, 0); seen.clear(); at = now; advance(8000, lambda: len(seen) > 20); first = seen[0][0] - at if seen else -1; whole = seen[0][1] % 4000000 if seen else -1
    # it can only begin at a whole picture, one every 4 s here, and what is due within 1.5 s has been thrown away already
    check("it stands again: the picture is back after %d ms" % first, 0 <= first <= 5700 and len(seen) > 20, (len(seen), first, whole, the_log()[-600:]))
    if Own.on: check("and it begins with a whole one", whole == 0, whole)


def story_film2():
    k = film()
    place(2); a = drawn.get("n", 0); advance(800); check("nothing is drawn while the app is collapsed; its tile names the film", drawn.get("n", 0) == a and tiles[-1] == "Northern Lights", tiles[-3:]); place(4)
    place(2); s = state()["play"]; b = s["ms"]; gaps.clear(); advance(11000); s = state()["play"]; check("collapsed for longer: the sound goes on without a gap", s["ms"] - b > 10000 and not gaps, (b, s, gaps))
    place(4); seen.clear(); advance(5000, lambda: len(seen) > 10); check("and the picture comes back", len(seen) > 10, len(seen))


def story_film3():
    k = film()
    api("POST", "seek", ms=25000); seen.clear(); s = until(lambda s: s["play"]["state"] == "playing" and s["play"]["ms"] > 26000); check("a jump: picture and sound go on there", s is not None and len(seen) > 10, (state()["play"], len(seen)))
    api("POST", "act", what="pause"); advance(300); a = len(seen); b = Decoder.pictures; advance(9000); check("paused for a while: the picture stands, the decoder waits and is not started anew", len(seen) == a and state()["play"]["state"] == "paused" and Decoder.pictures - b < 20 and Decoder.opened == 1, (len(seen) - a, Decoder.pictures - b, Decoder.opened))
    seen.clear(); api("POST", "act", what="resume"); advance(1500); ts = [x[1] for x in seen]; check("and it goes on with the next picture", len(ts) > 25 and max(b - a for a, b in zip(ts, ts[1:])) == 40000, ts[:6])
    api("POST", "act", what="stop"); advance(10000); emit("picture(int,int,int,int)", 0, 0, 0, 0); advance(500)
    check("stopped: the decoder is closed in good order", Decoder.log[-1][0] == "freed" and Decoder.log[-1][1:] == (1, 0), Decoder.log[-5:])
    check("and no mark of a bad end stays", not os.path.exists(os.path.join(DATA, "decoder.try")))
    api("POST", "play", id=k, list="", ms=0); advance(4000); leaving[0] = True; advance(6000, lambda: gui not in threads)
    check("the app is closed in the middle of a film: decoder closed, server told", gui not in threads and Decoder.log[-1][0] == "freed" and pms.timeline[-1][1] == "stopped", (Decoder.log[-3:], pms.timeline[-3:], the_log()[-800:]))
    print("      drawn %d times, decoder saw %d pictures" % (drawn["n"], Decoder.pictures))


def story_own(): story_film(20); check("the car's decoder is not touched", Decoder.opened == 0 and not Decoder.log, Decoder.log)


def story_own2():
    k = film(20)
    api("POST", "seek", ms=25000); seen.clear(); s = until(lambda s: s["play"]["state"] == "playing" and s["play"]["ms"] > 26000); ts = [x[1] for x in seen if x[1] > 24000000]
    check("a jump: picture and sound go on there, only whole and right pictures", s is not None and len(ts) > 10 and ts == sorted(set(ts)) and -1 not in [x[1] for x in seen], (state()["play"], [x[1] for x in seen][:12], the_log()[-300:]))
    api("POST", "act", what="pause"); advance(300); a, b = len(seen), Own.n; advance(9000); check("paused: the picture stands, the decoder waits", len(seen) == a and Own.n - b < 20, (len(seen) - a, Own.n - b))
    seen.clear(); api("POST", "act", what="resume"); advance(1500); ts = [x[1] for x in seen]; check("and it goes on with the next picture", len(ts) > 25 and max(b - a for a, b in zip(ts, ts[1:])) == 40000, ts[:6])
    place(2); gaps.clear(); b = state()["play"]["ms"]; advance(6000); check("collapsed: the sound goes on", state()["play"]["ms"] - b > 5000 and not gaps, gaps)
    place(4); seen.clear(); advance(6000, lambda: len(seen) > 10); check("and the picture comes back", len(seen) > 10, len(seen))
    api("POST", "act", what="stop"); advance(10000); check("stopped: the decoder is closed", "own decoder closed" in the_log(), the_log()[-600:])
    api("POST", "play", id=k, list="", ms=0); advance(4000); leaving[0] = True; advance(6000, lambda: gui not in threads)
    check("the app is closed in the middle of a film", gui not in threads and pms.timeline[-1][1] == "stopped", (pms.timeline[-3:], the_log()[-800:]))


def story_slow():
    """the processor is too slow for it: the car's decoder takes over"""
    film(95); end = now + 25000
    while now < end and not Decoder.pictures: advance(250)
    check("the app's own decoder does not keep up: the car's takes over", Decoder.pictures > 0 and "now the car's decoder" in the_log(), the_log()[-1500:])
    Own.on = False; advance(2500); seen.clear(); advance(4000); ts = [x[1] for x in seen]; check("and the film runs smoothly: %d pictures in 4 s" % len(ts), len(ts) >= 95 and ts == sorted(set(ts)), (len(ts), the_log()[-900:]))
    n = Own.n; api("POST", "set", key="decoder", value=1); advance(6000); check("chosen in the settings: back to the app's own at once", Own.n > n and Decoder.log[-1][0] == "freed", (Own.n - n, Decoder.log[-3:]))


def story_tooslow():
    """an IHU 3.0 that is too slow as well: smaller pictures are asked for"""
    missing.add("libomxr_core.dll"); film(95); s = until(lambda s: s["play"]["level"] == 1, 30000)
    check("too slow, and no other decoder: smaller pictures are asked for", s is not None and "640x360" in str(pms.asked), (state()["play"], the_log()[-1200:]))


def story_held():
    """the last run ended while the car's decoder was starting"""
    os.makedirs(DATA, exist_ok=True); open(os.path.join(DATA, "decoder.try"), "w").write("1"); Own.begin(20); start(); login(); place(4); api("POST", "set", key="decoder", value=2)
    k = pms.lib.of("movie")[0]["ratingKey"]; api("POST", "play", id=k, list="", ms=0); emit("picture(int,int,int,int)", 10, 140, 748, 421); until(lambda s: s["play"] and s["play"]["state"] == "playing", 30000); tell(Car.hu, 2, 0, 0); advance(5000)
    check("the car's decoder is left alone, the app's own shows the film", Decoder.opened == 0 and len(seen) > 20 and os.path.exists(os.path.join(DATA, "decoder.try")), (Decoder.opened, len(seen), the_log()[-900:]))
    api("POST", "set", key="decoder", value=0); advance(500); api("POST", "set", key="decoder", value=2); Own.on = False; advance(12000); check("chosen again by hand: it is tried", Decoder.opened == 1 and not os.path.exists(os.path.join(DATA, "decoder.try")), (Decoder.opened, the_log()[-900:]))


def story_odd():
    """a decoder that keeps the times to itself, or that does not put the pictures in order: they are shown in order all the same"""
    film(); seen.clear(); advance(3000); ts = [x[1] for x in seen]
    check("in order: %d in 3 s" % len(ts), len(ts) > 60 and ts == sorted(set(ts)), (len(ts), ts[:20]))


story_greedy, story_notimes, story_unordered = story_film, story_odd, story_odd


def loud(a, b=None):
    import array
    x = array.array("h"); x.frombytes(bytes(Car.played[a:b])[: (len(Car.played[a:b]) & ~3)]); return x[0::2]


def story_music():
    start(); login(); al = pms.lib.of("album")[0]; tr = pms.lib.kids[al["ratingKey"]]
    api("POST", "play", id=tr[0]["ratingKey"], list="/library/metadata/%s/children" % al["ratingKey"])
    s = until(lambda s: s["play"] and s["play"]["ms"] > 1500, 30000); check("a song plays", s is not None and s["play"]["count"] == 5, (state()["play"], the_log()[-2000:]))
    check("on the car's output for media, at 48000", (Car.dev, Car.rate) == (5, 48000), (Car.dev, Car.rate))
    x = loud(-48000 * 4); ups = sum(1 for a, b in zip(x, x[1:]) if a < 0 <= b); check("it is the tone of the song: %d Hz" % ups, abs(ups - 660) <= 3 and max(x) > 2000, (ups, max(x)))
    advance(4500); check("the driver display shows it, with the cover", Car.dim and Car.dim[-1] == (["Plex", "The Tin Kites", "Harbour Songs", "Opening"], (200, 200)), Car.dim[-2:])
    check("the sound has not run dry", len(gaps) <= 1, gaps)
    api("POST", "seek", ms=17000); advance(600); a = len(Car.played); s = until(lambda s: s["play"]["at"] == 1 and s["play"]["ms"] > 1000); x = loud(a + 48000 * 2)
    quiet = max((len(q) for q in "".join("1" if max(map(abs, x[i:i + 240])) > 200 else "0" for i in range(0, len(x) - 240, 240)).split("1")), default=0) * 5
    check("the next song follows without a gap: %d ms of silence at most" % quiet, s is not None and quiet <= 60, state()["play"])
    check("the buttons beside the knob", key(0x01000083) == 1 and until(lambda s: s["play"]["at"] == 2, 8000) is not None, state()["play"])
    key(0x01000086); s = until(lambda s: s["play"]["state"] == "paused", 4000); check("pause by the button", s is not None); key(0x01000086); until(lambda s: s["play"]["state"] == "playing", 6000)
    Car.free = False; tell(Car.listener, 5, 0); s = until(lambda s: s["play"]["lost"] and s["play"]["state"] == "paused", 6000); check("the radio takes the sound: paused, and the car is told", s is not None and "stopped" in Car.log and Car.log[-2:].count("close") == 1, (state()["play"], Car.log[-4:]))
    Car.free = True; tell(Car.listener, 4, 1); s = until(lambda s: s["play"]["state"] == "playing", 6000); check("given back: it plays on", s is not None, state()["play"])
    advance(1000); check("the server hears where it is", any(t[1] == "playing" for t in pms.timeline), pms.timeline[-3:])


def story_30():
    missing.add("libomxr_core.dll"); film(20); n = len(seen); advance(3000); check("without the decoder of the 3.2: films play with the app's own", len(seen) - n > 65 and -1 not in [x[1] for x in seen], len(seen) - n)
    api("POST", "set", key="decoder", value=2); advance(6000); n = len(seen); advance(3000); check("the car's decoder is asked for in the settings, and there is none: the app's own goes on", len(seen) - n > 65 and Decoder.opened == 0, (len(seen) - n, the_log()[-900:]))
    api("POST", "play", id=pms.lib.of("track")[0]["ratingKey"], list=""); check("music plays", until(lambda s: s["play"] and s["play"]["ms"] > 500, 20000) is not None, state()["play"])


def story_noqml():
    start(); check("main.qml cannot be loaded: the plain page comes", len(sources) == 2 and sources[1].endswith("Rescue.qml"), sources)


try:
    globals()["story_" + STORY]()
    check("every thread begins at ARM code, as the program itself does", not thumb_threads, thumb_threads)
    check("nothing was written behind a block of memory", not fences(), fences())
    check("no call without a stand-in", not unknown, unknown)
    ok = ("\\hdd3\\qt\\0x0000005a\\data", "\\hdd3\\homebrew")
    check("written to: its own data folder and the logs all apps share", all(w.lower().startswith(ok) or ok[0].startswith(w.lower()) for w in written), written)
    big = [(t.name, t.used(), t.reserved) for t in all_threads]
    check("stacks are large enough; the fullest: %d of %d kB" % max((u >> 10, r >> 10) for _, u, r in big), all(u < r * .7 for _, u, r in big), big)
except Exception as e:
    import traceback; traceback.print_exc(); fails.append(repr(e))
if VERBOSE or fails:
    try: print(the_log()[-5000:])
    except OSError: pass
print("%s, %s: memory %d kB, %d s of the unit in %.0f s" % (STORY, CPU, (heap_at - HEAP) // 1024, now // 1000, time.time() - started), flush=True)
os._exit(1 if fails else 0)
