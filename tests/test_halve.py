"""test_halve.py - core/media/halve.h against the plain way to say it"""
import os, subprocess, sys, tempfile
sys.path.insert(0, os.path.dirname(os.path.dirname(os.path.abspath(__file__)))); sys.path.insert(0, os.path.join(sys.path[0], "ihu"))
import toolchain
C = """#include "media/halve.h"
int main(void){static u32 a[480],b[240],c[240];u8*f=(u8*)a,*y=(u8*)b,*u=(u8*)c;u32 i;for(i=0;i<1920;i++)f[i]=(u8)(i*i*7+i*13);
halve_y(y,f,1920);halve_uv(u,f,1920);for(i=0;i<960;i++)if(y[i]!=(f[2*i]+f[2*i+1])/2||u[i]!=f[i/2*4+i%2])return 1;return 0;}"""
d = tempfile.mkdtemp(); p = os.path.join(d, "t.c"); open(p, "w").write(C)
cc = ["/usr/bin/clang"] if sys.platform == "darwin" else toolchain.zig("cc")
subprocess.check_call(cc + ["-O2", "-w", "-I", "core", "-o", os.path.join(d, "t"), p], cwd=os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
subprocess.check_call([os.path.join(d, "t")]); print("ok    halve")
