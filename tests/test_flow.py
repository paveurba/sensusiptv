"""test_flow.py - what the waiting pictures of an HD channel take up in memory (core/media/flow.c), over ten minutes of one"""
import os, subprocess, sys, tempfile
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__))); sys.path.insert(0, os.path.join(ROOT, "ihu"))
import toolchain
C = """#include <stdio.h>
#include <stdlib.h>
#include "media/flow.c"
static size_t held, most;
void *pl_alloc(u32 n){size_t*p=calloc(1,n+16);*p=n;held+=n;if(held>most)most=held;return p+2;}
void pl_free(void*q){if(q){size_t*p=(size_t*)q-2;held-=*p;free(p);}}
pl_mutex pl_mutex_new(void){return (pl_mutex)&held;} void pl_take(pl_mutex m){} void pl_give(pl_mutex m){} void pl_sleep(u32 m){abort();}
int main(void){static u8 b[300000];static vpic v;u32 i,seed=1,sound;pcm_start();sound=held;pcm_flush(1);
for(i=0;i<30000;i++){u32 n;seed=seed*1103515245u+12345u;n=i%50==0?200000+(seed>>16)%87000:i%4==0?30000+(seed>>16)%60000:2000+(seed>>16)%9000;b[0]=(u8)i;
if(i>=130&&(!vq_take(&v)||v.p[0]!=(u8)(i-130)||v.pts!=i-130))return 1;if(!vq_put(1,b,n,i,1920,1080))return 2;}
printf("%u\\n",(u32)((most-sound)>>10));return 0;}"""
d = tempfile.mkdtemp(); p = os.path.join(d, "t.c"); open(p, "w").write(C)
cc = ["/usr/bin/clang", "-D_FORTIFY_SOURCE=0"] if sys.platform == "darwin" else toolchain.zig("cc")
subprocess.check_call(cc + ["-O1", "-w", "-I", os.path.join(ROOT, "core"), "-o", os.path.join(d, "t"), p])
kb = int(subprocess.check_output([os.path.join(d, "t")]))
print("%s flow: %d kB at most for the waiting pictures" % ("ok   " if kb < 11000 else "FAIL ", kb)); sys.exit(kb >= 11000)
