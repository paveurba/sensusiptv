"""try_playlist.py playlist.m3u8 [name ...] - plays channels of a real playlist through the core for some seconds each. Prints names, never addresses."""
import os
import sys
import time
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from core import Core  # noqa: E402

c = Core()
try:
    d = os.path.join(c.root, "UH1"); os.makedirs(d)
    open(os.path.join(d, "a.m3u8"), "wb").write(open(sys.argv[1], "rb").read())
    print(c.post("usb"), c.state()["channels"], "channels")
    for i in c.get("list", size=200)["items"]:
        if sys.argv[2:] and i["n"] not in sys.argv[2:]:
            continue
        t = time.time(); began = None
        c.post("play", k=i["k"], s=c.state()["serial"], g=i["g"])
        while time.time() - t < 14:
            p = c.state()["play"] or {}
            if p.get("ms", 0) > 200 and began is None: began = time.time() - t
            if p.get("state") == "failed": break
            time.sleep(.1)
        print("%-26s %-8s begins %s s, at %5d ms, %dx%d, sounds %s %s%s" % (i["n"], p.get("state"), "%.1f" % began if began else "-", p.get("ms", 0), p.get("w", 0), p.get("h", 0), ",".join(p.get("sounds", [])), p.get("why", ""), p.get("note", "")))
    print("\n".join(l for l in c.log().splitlines() if "jump" in l or "nothing more" in l or "status" in l or "slower" in l))
finally:
    c.close()
