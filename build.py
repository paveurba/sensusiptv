#!/usr/bin/env python3
"""Build the IPTV player for the Sensus head unit.

  python build.py host      the core as a program for this computer (Mac or Windows), for the tests and the preview
  python build.py ihu       the program for the head unit
  python build.py package   build/pkg: the app folder as it sits on the unit
  python build.py car <XX>  build/car: a VBF for a USB stick; XX = version letters, higher every time
  python build.py repo <folder>   puts the package into a Homebrew repository, with SPAppstore's repo-tool.py
  python build.py all       host + package

Needs Python and `pip install ziglang` (zig is the compiler, linker and archiver)."""
import glob
import os
import re
import shutil
import subprocess
import sys
from concurrent.futures import ThreadPoolExecutor

HERE = os.path.dirname(os.path.abspath(__file__))
SDK = os.path.join(HERE, "ihu", "openihu")
OUT = os.path.join(HERE, "build")
CONF = os.path.join(HERE, "app.conf")
BR = os.path.join(HERE, "third_party", "bearssl")
BR_SRC = sorted(glob.glob(os.path.join(BR, "src", "**", "*.c"), recursive=True))
BR_INC = ["-I", os.path.join(BR, "inc"), "-I", os.path.join(BR, "src")]
CORE = sorted(glob.glob(os.path.join(HERE, "core", "**", "*.c"), recursive=True))
VIEW = os.path.join(HERE, "view")
HEADERS = [f for d in ("core", "view", "ihu") for f in glob.glob(os.path.join(HERE, d, "**", "*"), recursive=True) if f.endswith((".h", ".imports", ".spec"))]
INC = ["-I", os.path.join(HERE, "core")]
# FFmpeg's H.264 decoder: of FFmpeg only what is needed for it, and h264/ in place of the rest (all as in Android Auto+)
FF, FF_PORT = os.path.join(HERE, "third_party", "ffmpeg"), os.path.join(HERE, "h264")
FF_FLAGS = ("-w -std=c11 -fno-math-errno -fbuiltin -ffunction-sections -fdata-sections -DHAVE_AV_CONFIG_H".split()
            + ["-I", FF_PORT, "-I", os.path.join(FF_PORT, "libc"), "-I", FF])
FF_C = ("cabac golomb h2645_parse h2645_vui h2645data h264_cabac h264_cavlc h264_direct h264_loopfilter h264_mb h264_parse h264_picture h264_ps h264_refs h264_slice "
        "h264chroma h264data h264dec h264dsp h264idct h264pred h264qpel mathtables refstruct startcode vlc videodsp").split()
FF_ARM = ("h264chroma_init_arm.c h264cmc_neon.S h264dsp_init_arm.c h264dsp_neon.S h264idct_neon.S h264pred_init_arm.c h264pred_neon.S h264qpel_init_arm.c "
          "h264qpel_neon.S hpeldsp_neon.S videodsp_armv5te.S videodsp_init_arm.c videodsp_init_armv5te.c").split()
FF_H = glob.glob(os.path.join(FF_PORT, "**", "*.h"), recursive=True)
WARN = ["-Wall", "-Wextra", "-Wno-missing-field-initializers"]

sys.path.insert(0, os.path.join(HERE, "ihu"))
import manifest  # noqa: E402
import toolchain  # noqa: E402


def version():
    c = manifest.read_conf(CONF)
    return c["VersionName"], int(c["Version"])


def flags():
    name, code = version()
    return ['-DST_VERSION="%s"' % name, "-DST_VERSION_CODE=%d" % code]


def ffmpeg_sources(arm):
    lib = os.path.join(FF, "libavcodec")
    f = [os.path.join(lib, n + ".c") for n in FF_C] + [os.path.join(FF, "libavutil", n) for n in ("log2_tab.c", "reverse.c")] + [os.path.join(FF_PORT, "h264.c")]
    return f + ([os.path.join(lib, "arm", n) for n in FF_ARM] + [os.path.join(FF_PORT, "arm.S")] if arm else [])


def compile_all(cc, opts, srcs, objdir, label, also=()):
    """compiles what is newer than its object; returns the objects"""
    os.makedirs(objdir, exist_ok=True)
    newest = max(os.path.getmtime(f) for f in list(also) + [toolchain.__file__])
    todo, objs, failed = [], [], []
    for src in srcs:
        obj = os.path.join(objdir, os.path.splitext(os.path.basename(src))[0] + ".o")
        objs.append(obj)
        if not os.path.isfile(obj) or max(newest, os.path.getmtime(src)) > os.path.getmtime(obj):
            todo.append((src, obj))
    if todo:
        print("compiling %d file(s) for %s" % (len(todo), label), flush=True)

    def one(job):
        r = subprocess.run(cc + opts + ["-c", "-o", job[1], job[0]], capture_output=True, text=True)
        if r.returncode:
            failed.append(os.path.basename(job[0]) + "\n" + r.stderr.strip())
        elif r.stderr.strip():
            print(r.stderr.strip())
    with ThreadPoolExecutor(min(12, os.cpu_count() or 4)) as pool:
        list(pool.map(one, todo))
    if failed:
        sys.exit("FAILED:\n" + "\n".join(failed))
    return objs


def host():
    out = os.path.join(OUT, "host")
    mac = sys.platform == "darwin"                           # there the sound output needs the system's own headers
    cc = ["/usr/bin/clang"] if mac else toolchain.zig("cc")
    cpu = "-D_FORTIFY_SOURCE=0" if mac else "-mcpu=baseline"                                   # for any PC, not only the one it is built on
    br = compile_all(cc, [cpu, "-O2", "-w"] + BR_INC, BR_SRC, os.path.join(out, "bearssl"), "the PC (BearSSL)")
    br += compile_all(cc, [cpu, "-O2", "-fno-sanitize=undefined"] + FF_FLAGS, ffmpeg_sources(False), os.path.join(out, "ffmpeg"), "the PC (FFmpeg's H.264 decoder)", FF_H)
    objs = compile_all(cc, [cpu, "-O2", "-g"] + WARN + INC + BR_INC + flags(), CORE, os.path.join(out, "core"), "the PC", HEADERS + [CONF])
    exe = os.path.join(out, "iptvcore.exe")
    toolchain.run_rsp(cc, [cpu, "-o", exe] + objs + br + (["-framework", "AudioToolbox"] if mac else ["-lws2_32", "-lwinmm"]), out)
    print("built", exe)
    return exe


def ihu():
    out = os.path.join(OUT, "ihu")
    tc = toolchain.Ihu(SDK, out)
    tc.imports("coredll", [os.path.join(SDK, "spec", "coredll.spec"), os.path.join(HERE, "ihu", "coredll_iptv.spec")])
    tc.imports("ws2", [os.path.join(HERE, "ihu", "ws2.spec")], prelude='#include "ihu_ws2_types.h"')
    tc.cxx_imports("qt", os.path.join(VIEW, "qt.imports"))
    tc.cflags.append("-ffile-prefix-map=%s=." % HERE)        # no path of this PC in the program
    br_flags = ["-DBR_USE_WIN32_RAND=0", "-DBR_USE_WIN32_TIME=0", "-DBR_USE_UNIX_TIME=0", "-DBR_USE_URANDOM=0", "-DBR_USE_GETENTROPY=0",
                "-DBR_LE_UNALIGNED=0", "-DBR_BE_UNALIGNED=0", "-I", os.path.join(HERE, "ihu", "libc")] + BR_INC
    own = INC + br_flags + ["-DST_IHU", "-I", os.path.join(HERE, "ihu"), "-I", VIEW] + flags()
    objs = compile_all(tc.cc, tc.cflags + ["-w"] + br_flags, BR_SRC, os.path.join(out, "bearssl"), "the IHU (BearSSL)")
    objs += compile_all(tc.cc, tc.cflags + FF_FLAGS + ["-mfpu=neon"], ffmpeg_sources(True), os.path.join(out, "ffmpeg"), "the IHU (FFmpeg's H.264 decoder)", FF_H)
    objs += compile_all(tc.cc, tc.cflags + own + WARN, CORE, os.path.join(out, "core"), "the IHU (core)", HEADERS + [CONF])
    objs += compile_all(tc.cc, tc.cflags + own + WARN, sorted(glob.glob(os.path.join(VIEW, "*.c"))), os.path.join(out, "unit"), "the IHU (unit)", HEADERS + [CONF])
    objs += compile_all(tc.cxx, tc.cflags + tc.cxxflags + own + ["-Wall"], sorted(glob.glob(os.path.join(VIEW, "*.cpp"))), os.path.join(out, "view"), "the IHU (window)", HEADERS + [CONF])
    return tc.link(manifest.read_conf(CONF)["ViewProcess"], objs, ["coredll", "ws2", "qt"])


def content(app):
    """what both the package and the stand-in unit of the tests need next to the program"""
    os.makedirs(app, exist_ok=True)
    shutil.copy(os.path.join(HERE, "content", "cacert.pem"), app)          # Mozilla's roots, as certifi has them: renew it now and then


def package():
    exe = ihu()
    pkg = os.path.join(OUT, "pkg")
    shutil.rmtree(pkg, ignore_errors=True)
    shutil.copytree(os.path.join(HERE, "qml"), os.path.join(pkg, "qml"))
    for f in glob.glob(os.path.join(HERE, "assets", "*.png")):
        shutil.copy(f, pkg)
    content(pkg)
    for f in (exe, os.path.join(HERE, "LICENSE"), os.path.join(HERE, "THIRD-PARTY.md")):
        shutil.copy(f, pkg)
    shutil.copytree(os.path.join(HERE, "licenses"), os.path.join(pkg, "licenses"))
    manifest.write_manifest(manifest.read_conf(CONF), os.path.join(pkg, "ManifestFile.ini"))
    size = sum(os.path.getsize(os.path.join(r, f)) for r, _, fs in os.walk(pkg) for f in fs)
    print("package folder %s (%d kB)" % (pkg, size // 1024))
    return pkg


def car(letters):
    if not re.fullmatch("[A-Z]{2}", letters):
        sys.exit("the version letters are two capitals: AA, AB, ...")
    pkg, out = package(), os.path.join(OUT, "car")
    lzss = os.path.join(OUT, "lzss.exe" if os.name == "nt" else "lzss")
    subprocess.check_call(toolchain.zig("cc") + ["-O2", "-w", "-o", lzss, os.path.join(HERE, "tools", "lzss.c")])
    shutil.rmtree(out, ignore_errors=True)
    subprocess.check_call([sys.executable, os.path.join(HERE, "tools", "deploy-vbf.py"), "pack", pkg, out, "--lzss", lzss,
                           "--sw-version", letters, "--app-version", version()[0]])


def repo(folder):
    tool = os.path.join(os.environ.get("SPAPPSTORE") or os.path.join(os.path.dirname(HERE), "SPAppstore"), "tools", "repo-tool.py")
    subprocess.check_call([sys.executable, tool, "add", folder, package(), "--version", version()[0], "--author", "Paveurba", "--ihu", "3.2",
                           "--summary", "IPTV player for your own M3U playlist"])
    subprocess.check_call([sys.executable, tool, "check", folder])


if __name__ == "__main__":
    cmd = sys.argv[1] if len(sys.argv) > 1 else "all"
    if cmd == "host": host()
    elif cmd == "ihu": ihu()
    elif cmd == "package": package()
    elif cmd == "car" and len(sys.argv) == 3: car(sys.argv[2])
    elif cmd == "repo" and len(sys.argv) == 3: repo(sys.argv[2])
    elif cmd == "all": host(); package()
    else: sys.exit(__doc__)
