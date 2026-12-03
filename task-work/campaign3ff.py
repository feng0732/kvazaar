#!/usr/bin/env python3 -I
"""FFmpeg roundtrip campaign for the current (V2) Kvazaar build:
encode lossless+implicit-rdpcm, decode with SYSTEM ffmpeg 6.1, compare
all planes against the source."""
import os, subprocess, random, struct

ROOT = "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d"
WORK = os.path.join(ROOT, "task-work", "campaign3ff")
KVZ = os.path.join(ROOT, "src", "kvazaar")
FFMPEG = "/usr/bin/ffmpeg"
os.makedirs(WORK, exist_ok=True)

def sh(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)

def gen(path, w, h, frames, fmt, seed):
    if fmt == "yuv420p": comps=[(w,h,1),(w//2,h//2,1),(w//2,h//2,1)]; const=128
    elif fmt == "yuv422p": comps=[(w,h,1),(w//2,h,1),(w//2,h,1)]; const=128
    elif fmt == "yuv444p": comps=[(w,h,1),(w,h,1),(w,h,1)]; const=128
    else: comps=[(w,h,2),(w//2,h//2,2),(w//2,h//2,2)]; const=512
    with open(path,"wb") as f:
        for fr in range(frames):
            for ci,(pw,ph,bpp) in enumerate(comps):
                for y in range(ph):
                    for x in range(pw):
                        if ci==0:
                            maxv = 255 if bpp==1 else 1023
                            v=(x*3+y*5+(x*x)//37+(y*y)//53+seed*17+fr*31)&maxv
                            if (x//8)%4==0: v=(y*7+seed+fr)&maxv
                            if (y//8)%4==1: v=(x*7+seed+fr)&maxv
                            if x%16==0 or y%16==0: v=(v+(128 if bpp==1 else 512))&maxv
                        else:
                            v=const
                        if bpp==1: f.write(bytes([v]))
                        else: f.write(struct.pack("<H",v))

def mand(path,w,h,frames,pix):
    r=sh([FFMPEG,"-y","-f","lavfi","-i",f"mandelbrot=size={w}x{h}:rate=1",
          "-vframes",str(frames),"-pix_fmt",pix,"-f","rawvideo",path])
    return r.returncode==0

def compare(src, dec, w,h,fmt,frames):
    if fmt=="yuv420p": sizes=[w*h,w*h//4,w*h//4]; bpp=1
    elif fmt=="yuv422p": sizes=[w*h,w*h//2,w*h//2]; bpp=1
    elif fmt=="yuv444p": sizes=[w*h,w*h,w*h]; bpp=1
    else: sizes=[w*h*2,w*h//2,w*h//2]; bpp=2
    fb=sum(sizes); nd=0; md=0; first=[]
    for fr in range(frames):
        off=fr*fb
        if off+fb>len(dec): return f"SHORT dec={len(dec)} need={off+fb}",[]
        so=0
        for ci,sz in enumerate(sizes):
            a=src[off+so:off+so+sz]; b=dec[off+so:off+so+sz]
            if bpp==1:
                for i in range(min(len(a),len(b))):
                    d=abs(a[i]-b[i])
                    if d:
                        nd+=1; md=max(md,d)
                        if len(first)<8: first.append((fr,ci,i,d))
            else:
                for i in range(min(len(a),len(b))//2):
                    va=struct.unpack_from("<H",a,i*2)[0]; vb=struct.unpack_from("<H",b,i*2)[0]
                    d=abs(va-vb)
                    if d:
                        nd+=1; md=max(md,d)
                        if len(first)<8: first.append((fr,ci,i,d))
            so+=sz
    return f"ndiff={nd} max={md}", first

def run(name,w,h,frames,fmt,extra,content="pattern",seed=1):
    d=os.path.join(WORK,name); os.makedirs(d,exist_ok=True)
    src=os.path.join(d,"src.yuv"); hevc=os.path.join(d,"o.hevc"); dec=os.path.join(d,"dec.yuv")
    if content=="mandelbrot":
        pix={"yuv420p":"yuv420p","yuv420p10le":"yuv420p10le"}[fmt]
        if not mand(src,w,h,frames,pix): return ("GENFAIL","")
    else:
        gen(src,w,h,frames,fmt,seed)
    infmt={"yuv420p":"P420","yuv422p":"P422","yuv444p":"P444","yuv420p10le":"P420"}[fmt]
    args=[KVZ,"-i",src,"--input-format",infmt,"--input-res",f"{w}x{h}","-n",str(frames),
          "--lossless","--implicit-rdpcm","-o",hevc]+extra
    if fmt=="yuv420p10le": args+=["--input-bitdepth","10"]
    r=sh(args)
    if r.returncode!=0: return ("ENCFAIL",r.stderr[-300:])
    pixout={"yuv420p":"yuv420p","yuv422p":"yuv422p","yuv444p":"yuv444p","yuv420p10le":"yuv420p10le"}[fmt]
    r=sh([FFMPEG,"-y","-i",hevc,"-f","rawvideo","-pix_fmt",pixout,dec])
    if r.returncode!=0 or not os.path.exists(dec): return ("FFFAIL",r.stderr[-300:])
    sb=open(src,"rb").read(); db=open(dec,"rb").read()
    msg,first=compare(sb,db,w,h,fmt,frames)
    return ("OK" if msg.startswith("ndiff=0") else "MISMATCH", msg, first[:6])

cases=[
 ("orig128",128,128,1,"yuv420p",["-p","1"],"pattern",1),
 ("mand128",128,128,1,"yuv420p",["-p","1"],"mandelbrot"),
 ("mand264x130",264,130,1,"yuv420p",["-p","1","--threads","2","--owf","1"],"mandelbrot"),
 ("mand256",256,256,1,"yuv420p",["-p","1"],"mandelbrot"),
 ("pat64",64,64,1,"yuv420p",["-p","1"],"pattern",2),
 ("pat130",130,130,1,"yuv420p",["-p","1"],"pattern",3),
 ("seed5",192,192,1,"yuv420p",["-p","1"],"pattern",5),
 ("multi3",128,128,3,"yuv420p",["-p","1"],"pattern",1),
 ("multi2mand",264,130,2,"yuv420p",["-p","1"],"mandelbrot"),
 ("fullsearch",128,128,1,"yuv420p",["-p","1","--full-intra-search"],"pattern",1),
 ("noasm",128,128,1,"yuv420p",["-p","1","--no-cpuid"],"pattern",1),
 ("10bit",128,128,1,"yuv420p10le",["-p","1"],"pattern",1),
 ("mand10",128,128,1,"yuv420p10le",["-p","1"],"mandelbrot"),
 ("444",128,128,1,"yuv444p",["-p","1"],"pattern",1),
]
fails=0
for c in cases:
    res=run(*c)
    print(f"[{res[0]}] {c[0]}: {res[1] if len(res)>1 else ''}",flush=True)
    if res[0]!="OK":
        fails+=1
        if len(res)>2: print("   first:",res[2])
print(f"\n{fails} failures / {len(cases)}")
