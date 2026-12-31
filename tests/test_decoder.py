"""The app's own picture decoder (core/media/own.c, FFmpeg's H.264 decoder as h264/ puts it together), against the ffmpeg of this PC.

    python build.py host && python build.py ihu
    python tests/test_decoder.py            pictures bit for bit, damage, and some pictures on the unit's processor
    python tests/test_decoder.py arm 40     the unit's processor only: so many pictures of each stream, and where the work is

Films have B-pictures, which Android Auto+'s streams have not: the decoder gives the pictures in the order in which they were coded. The number
of instructions says how the streams compare with each other, not how many pictures a second the car manages."""
import bisect, collections, os, re, struct, subprocess, sys, zlib
from concurrent.futures import ThreadPoolExecutor
HERE = os.path.dirname(os.path.abspath(__file__)); ROOT = os.path.dirname(HERE); OUT = os.path.join(ROOT, "build", "decoder")
sys.path[:0] = [ROOT, os.path.join(ROOT, "ihu")]
import build, toolchain

# moving shapes with grain: harder than most films. The rates are those the app asks for
LIVELY = "mandelbrot=s=%s:r=24:start_scale=0.3:end_scale=0.0005:end_pts=400,noise=alls=8:allf=t"
STREAMS = {
    "little": ("640x360", 700, "-preset veryfast -profile:v high -bf 3"),
    "standard": ("854x480", 1500, "-preset veryfast -profile:v high -bf 3"),
    "high": ("854x480", 3000, "-preset veryfast -profile:v high -bf 3"),
    "manyrefs": ("854x480", 1500, "-preset slow -profile:v high -bf 4 -refs 6 -x264-params b-pyramid=normal:weightp=2:direct=auto:slices=3"),
    "main": ("720x304", 1200, "-preset medium -profile:v main -bf 2"),
    "small": ("176x144", 300, "-preset medium -profile:v high -bf 2"),
}


def pictures(b):
    """Annex B into coded pictures: a new one begins with the first slice of it, or with what stands before that"""
    at = [m.start() - (b[m.start() - 1:m.start()] == b"\0") for m in re.finditer(b"\0\0\1", b)] + [len(b)]
    out, now, full = [], b"", False
    for a, e in zip(at, at[1:]):
        n = b[a:e]; h = n[n.index(b"\1") + 1:]; kind = h[0] & 31
        if full and (kind in (6, 7, 8, 9) or (kind in (1, 5) and h[1] & 0x80)): out.append(now); now, full = b"", False
        now += n; full |= kind in (1, 5)
    return out + [now]


def stream(name, frames=72):
    size, rate, how = STREAMS[name]; w, h = map(int, size.split("x")); f = os.path.join(OUT, name + ".h264"); ts = os.path.join(OUT, name + ".ts")
    if not os.path.isfile(ts):
        subprocess.run(["ffmpeg", "-v", "error", "-y", "-f", "lavfi", "-i", LIVELY % size, "-frames:v", str(frames), "-c:v", "libx264", "-pix_fmt", "yuv420p", "-b:v", "%dk" % rate, "-maxrate", "%dk" % rate,
                        "-bufsize", "%dk" % rate, "-g", "36", "-threads", "2"] + how.split() + [ts], check=True)
    subprocess.run(["ffmpeg", "-v", "error", "-y", "-i", ts, "-c", "copy", "-f", "h264", f], check=True)
    raw = subprocess.run(["ffmpeg", "-v", "error", "-i", ts, "-fps_mode", "passthrough", "-f", "rawvideo", "-pix_fmt", "yuv420p", "-"], check=True, capture_output=True).stdout
    pts = [int(x.strip().strip(",")) for x in subprocess.run(["ffprobe", "-v", "error", "-show_entries", "packet=pts", "-of", "csv=p=0", ts], check=True, capture_output=True, text=True).stdout.split() if x.strip(", \r")]
    n = w * h * 3 // 2; shown = [(w, h, zlib.adler32(raw[i:i + n])) for i in range(0, len(raw), n)]
    sent = pictures(open(f, "rb").read()); order = sorted(pts)
    assert len(sent) == len(shown) == len(pts) == frames, (name, len(sent), len(shown), len(pts))
    assert pts != order, "no B-pictures"
    return sent, [shown[order.index(p)] for p in pts]


def write(path, sent): open(path, "wb").write(b"".join(struct.pack("<I", len(s)) + s for s in sent))


def host():
    exe, o = os.path.join(OUT, "decoder.exe"), os.path.join(ROOT, "build", "host")
    ff = [os.path.join(o, "ffmpeg", os.path.splitext(os.path.basename(f))[0] + ".o") for f in build.ffmpeg_sources(False)]
    subprocess.check_call((["/usr/bin/clang", "-D_FORTIFY_SOURCE=0", "-D_time64=time"] if sys.platform == "darwin" else toolchain.zig("cc") + ["-mcpu=baseline"]) + ["-O2", "-w", "-fno-sanitize=undefined", "-I", os.path.join(ROOT, "core"), "-o", exe, os.path.join(HERE, "decoder_main.c"), os.path.join(ROOT, "core", "media", "own.c")] + ff)
    return exe


def compare(exe, name, sent, seen):
    f = os.path.join(OUT, name + ".bin"); write(f, sent)
    r = subprocess.run([exe, f], capture_output=True, text=True, check=True).stdout.split("\n")
    got = [(int(a), int(b), int(c), int(d, 16)) for a, b, c, d in (l.split() for l in r[:len(sent)])]; bad = [i for i, (g, s) in enumerate(zip(got, seen)) if g != (1,) + s]
    if bad: return "FAIL  %s: %d of %d pictures differ, the first is %d: %s" % (name, len(bad), len(seen), bad[0], got[bad[0]])
    if not r[len(sent)].endswith("left 0"): return "FAIL  %s: memory left: %s" % (name, r[len(sent)])
    # without the pictures that no other needs: the rest is the same
    need = [i for i, s in enumerate(sent) if ref(s)]; write(f, [sent[i] for i in need])
    r2 = subprocess.run([exe, f], capture_output=True, text=True, check=True).stdout.split("\n")
    if [int(l.split()[3], 16) for l in r2[:len(need)]] != [seen[i][2] for i in need]: return "FAIL  %s: with the unneeded pictures left out, the others change" % name
    return "ok    %s: %d pictures the same, bit for bit; the same with %d unneeded ones left out; %d kB of memory" % (name, len(sent), len(sent) - len(need), int(r[len(sent)].split()[1]) // 1024)


def ref(s): return next(s[m.end()] & 0x60 for m in re.finditer(b"\0\0\1", s) if s[m.end()] & 31 in (1, 5))


def damage(exe, k, name, sent, seconds):
    f = os.path.join(OUT, name + "-d.bin"); write(f, sent); r = subprocess.run([exe, f, str(seconds), str(k + 1)], capture_output=True, text=True)
    return "FAIL  %s, damaged: %d %s" % (name, r.returncode, r.stdout + r.stderr) if r.returncode else "ok    %s, damaged: %s" % (name, r.stdout.strip())


def arm_exe():
    d = os.path.join(OUT, "arm"); os.makedirs(d, exist_ok=True); tc = toolchain.Ihu(build.SDK, d)
    tc.imports("coredll", [os.path.join(build.SDK, "spec", "coredll.spec"), os.path.join(ROOT, "ihu", "coredll_iptv.spec")])
    objs = [os.path.join(ROOT, "build", "ihu", "ffmpeg", os.path.splitext(os.path.basename(f))[0] + ".o") for f in build.ffmpeg_sources(True)]
    for f in (os.path.join(HERE, "decoder_main.c"), os.path.join(ROOT, "core", "media", "own.c")):
        o = os.path.join(d, os.path.basename(f)[:-2] + ".o"); objs.append(o)
        subprocess.check_call(tc.cc + tc.cflags + ["-DST_IHU", "-I", os.path.join(ROOT, "ihu", "libc"), "-I", os.path.join(ROOT, "core"), "-w", "-c", "-o", o, f])
    return tc.link("decoder.exe", objs, ["coredll"])


class Unit:
    """the program on a Cortex-A9 without an operating system (after Android Auto+'s cluster_test.py): memory is all it asks for"""
    def __init__(self, exe):
        from unicorn import Uc, UC_ARCH_ARM, UC_MODE_ARM, UC_HOOK_CODE
        import unicorn.arm_const as ac
        self.ac, b = ac, open(exe, "rb").read(); pe = struct.unpack_from("<I", b, 0x3C)[0]; n, = struct.unpack_from("<H", b, pe + 6); osz, = struct.unpack_from("<H", b, pe + 20)
        entry, base, size = struct.unpack_from("<I", b, pe + 40)[0], struct.unpack_from("<I", b, pe + 52)[0], struct.unpack_from("<I", b, pe + 80)[0]
        uc = self.uc = Uc(UC_ARCH_ARM, UC_MODE_ARM); uc.ctl_set_cpu_model(ac.UC_CPU_ARM_CORTEX_A9)
        uc.mem_map(base, (size + 0xFFFF) & ~0xFFFF)
        for i in range(n):
            vs, va, rs, ro = struct.unpack_from("<IIII", b, pe + 24 + osz + 40 * i + 8); uc.mem_write(base + va, b[ro:ro + min(rs, vs)])
        self.STUB, self.HEAP, self.IN, self.STACK = 0x70000000, 0x20000000, 0x60000000, 0x30000000
        for a, m in ((self.STUB, 0x10000), (self.HEAP, 0x8000000), (self.IN, 0x200000), (self.STACK, 0x100000)): uc.mem_map(a, m)
        uc.reg_write(ac.UC_ARM_REG_C1_C0_2, uc.reg_read(ac.UC_ARM_REG_C1_C0_2) | 0xF << 20); uc.reg_write(ac.UC_ARM_REG_FPEXC, 1 << 30)
        self.names = []; imp, = struct.unpack_from("<I", b, pe + 24 + 96 + 8); u = lambda a: struct.unpack("<I", uc.mem_read(base + a, 4))[0]
        while u(imp + 12):
            t, i = u(imp + 16), 0; l = u(imp) or t
            while (v := u(l + 4 * i)):
                s = bytes(uc.mem_read(base + v + 2, 40)).split(b"\0")[0].decode(); uc.mem_write(base + t + 4 * i, struct.pack("<I", self.STUB + 16 * len(self.names) + 16)); self.names.append(s); i += 1
            imp += 20
        uc.mem_write(self.STUB, b"\xfe\xff\xff\xea" + b"\0" * 12 + b"\x1e\xff\x2f\xe1\0\0\0\0\0\0\0\0\0\0\0\0" * len(self.names))
        uc.hook_add(UC_HOOK_CODE, self.call, begin=self.STUB + 16, end=self.STUB + 0xFFFF)
        self.heap, self.free, self.size = self.HEAP, collections.defaultdict(list), {}
        self.lengths, self.where = {}, collections.Counter(); self.low = self.STACK + 0x100000
        t = self.run(base + entry, thumb=0); self.open, self.push, self.close, self.most, self.used = struct.unpack("<5I", uc.mem_read(t, 20))

    def call(self, uc, at, n, _):
        name = self.names[(at - self.STUB) // 16 - 1]; r = lambda i: uc.reg_read(self.ac.UC_ARM_REG_R0 + i); v = 0
        if name == "LocalAlloc":
            m = (r(1) + 15) & ~15
            if self.free[m]: v = self.free[m].pop(); uc.mem_write(v, bytes(m))
            else: v = self.heap; self.heap += m; self.size[v] = m
        elif name == "LocalFree":
            if r(0): self.free[self.size[r(0)]].append(r(0))
        else: raise SystemExit("FAIL  calls " + name)
        uc.reg_write(self.ac.UC_ARM_REG_R0, v)

    def run(self, at, *args, thumb=1):
        uc, ac = self.uc, self.ac
        for i, a in enumerate(args): uc.reg_write(ac.UC_ARM_REG_R0 + i, a)
        uc.reg_write(ac.UC_ARM_REG_SP, self.STACK + 0xFF000); uc.reg_write(ac.UC_ARM_REG_LR, self.STUB)
        uc.emu_start(at | thumb, self.STUB); return uc.reg_read(ac.UC_ARM_REG_R0)

    def measure(self):
        from unicorn import UC_HOOK_BLOCK
        from capstone import Cs, CS_ARCH_ARM, CS_MODE_THUMB
        cs = Cs(CS_ARCH_ARM, CS_MODE_THUMB)

        def block(uc, at, size, _):
            if (at, size) not in self.lengths: self.lengths[at, size] = sum(1 for _ in cs.disasm_lite(bytes(uc.mem_read(at, size)), at))
            self.where[at, size] += 1
            sp = uc.reg_read(self.ac.UC_ARM_REG_SP)
            if sp < self.low: self.low = sp
        self.uc.hook_add(UC_HOOK_BLOCK, block)

    def counted(self): return sum(self.lengths[k] * v for k, v in self.where.items())

    def picture(self, data):
        self.uc.mem_write(self.IN, data); r = self.run(self.push, self.IN, len(data), self.STACK)
        if r != 1: return r - (r >> 31 << 32), 0, 0, 0
        y, u, v, row, uvrow, w, h = struct.unpack("<7I", self.uc.mem_read(self.STACK, 28)); a = 1
        for k, p in enumerate((y, u, v)):
            pw, ph, pr = (w, h, row) if not k else (w // 2, h // 2, uvrow); m = bytes(self.uc.mem_read(p, pr * ph - (pr - pw)))
            for j in range(ph): a = zlib.adler32(m[j * pr:j * pr + pw], a)
        return 1, w, h, a


def functions(path): return sorted((int(m[2], 16), m[1]) for m in re.finditer(r"^ [0-9a-f]{4}:[0-9a-f]{8}\s+([^.\s]\S*)\s+([0-9a-f]{8,16})\s", open(path).read(), re.M))


def arm(name, frames, show):
    """in a process of its own: python tests/test_decoder.py one <stream> <pictures> <show>"""
    sent, seen = stream(name); u = Unit(os.path.join(OUT, "arm", "decoder.exe")); assert u.run(u.open) == 1
    u.measure(); each = []
    for i in range(min(frames, len(sent))):
        before = u.counted(); got = u.picture(sent[i]); each.append(u.counted() - before)
        if got != (1,) + seen[i]: print("FAIL  %s: picture %d on the unit's processor is not the same (%s)" % (name, i, got)); return 1
    u.run(u.close); left = struct.unpack("<I", u.uc.mem_read(u.used, 4))[0]; assert not left and sum(map(len, u.free.values())) == len(u.size), "memory left"
    rest = each[1:] or each; stack = u.STACK + 0xFF000 - u.low
    print("ok    %s on a Cortex-A9: %d pictures the same; %.1f million instructions for the first, %.1f on average for the others, %.1f at most; stack %d bytes" % (name, len(each), each[0] / 1e6, sum(rest) / len(rest) / 1e6, max(rest) / 1e6, stack))
    assert stack < 14 * 4096
    if show:
        names = functions(os.path.join(OUT, "arm", "decoder.map")); at = [a for a, _ in names]; total, c = u.counted(), collections.Counter()
        for (a, n), v in u.where.items(): c[names[max(0, bisect.bisect_right(at, a) - 1)][1]] += v * u.lengths[a, n]
        for f, v in c.most_common(12): print("      %5.1f %%  %s" % (100 * v / total, f))
    return 0


if __name__ == "__main__":
    a = sys.argv[1:]; os.makedirs(OUT, exist_ok=True)
    if a[:1] == ["one"]: sys.exit(arm(a[1], int(a[2]), int(a[3])))
    only = a[:1] == ["arm"]
    with ThreadPoolExecutor(6) as pool:
        made = dict(zip(STREAMS, pool.map(stream, STREAMS))); arm_exe(); lines = []
        if not only:
            exe = host(); lines = list(pool.map(lambda n: compare(exe, n, *made[n]), STREAMS)) + list(pool.map(lambda k: damage(exe, k[0], k[1], made[k[1]][0], 15), enumerate(STREAMS)))
        lines += pool.map(lambda n: (lambda r: (r.stdout + r.stderr).rstrip())(subprocess.run([sys.executable, os.path.abspath(__file__), "one", n, a[1] if len(a) > 1 else "8", str(int(only))], capture_output=True, text=True)), STREAMS)
    print("\n".join(lines)); bad = sum(not l.startswith("ok") for l in lines)
    sys.exit("FAILED: %d" % bad if bad else 0)
