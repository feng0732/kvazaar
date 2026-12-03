#!/usr/bin/env python3 -I
"""Broad HM roundtrip campaign: all planes, multi-frame, multiple formats."""
import os, subprocess, random, struct, sys

ROOT = "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d"
WORK = os.path.join(ROOT, "task-work", "campaign2")
KVZ = os.path.join(ROOT, "src", "kvazaar")
HM = os.path.join(ROOT, "task-work/upstream-repo/HM-src/bin/umake/gcc-13.3/x86_64/release/TAppDecoder")
FFMPEG = "/usr/bin/ffmpeg"
os.makedirs(WORK, exist_ok=True)

def sh(cmd):
    return subprocess.run(cmd, capture_output=True, text=True)

def mandelbrot(path, w, h, frames, pix):
    r = sh([FFMPEG, "-y", "-f", "lavfi", "-i", f"mandelbrot=size={w}x{h}:rate=1",
            "-vframes", str(frames), "-pix_fmt", pix, "-f", "rawvideo", path])
    return r.returncode == 0, r.stderr[-200:]

def pattern(path, w, h, frames, fmt, seed):
    rnd = random.Random(seed)
    if fmt == "yuv420p":
        cw, ch, bpp, maxv = w//2, h//2, 1, 255
        comps = [(w,h),(cw,ch),(cw,ch)]
    elif fmt == "yuv422p":
        cw, ch, bpp, maxv = w//2, h, 1, 255
        comps = [(w,h),(cw,ch),(cw,ch)]
    elif fmt == "yuv444p":
        cw, ch, bpp, maxv = w, h, 1, 255
        comps = [(w,h),(cw,ch),(cw,ch)]
    else:  # 10bit 420
        cw, ch, bpp, maxv = w//2, h//2, 2, 1023
        comps = [(w,h),(cw,ch),(cw,ch)]
    with open(path, "wb") as f:
        for fr in range(frames):
            for (pw, ph) in comps:
                for y in range(ph):
                    for x in range(pw):
                        if comps[0] == (pw, ph):  # luma with structure
                            v = (x*3 + y*5 + (x*x)//37 + (y*y)//53 + seed*17 + fr*31) & maxv
                            if (x // 8) % 4 == 0: v = (y*7 + seed + fr) & maxv
                            if (y // 8) % 4 == 1: v = (x*7 + seed + fr) & maxv
                            if x % 16 == 0 or y % 16 == 0: v = (v + 128) & maxv
                        else:
                            v = 128 if bpp == 1 else 512
                        if bpp == 1:
                            f.write(bytes([v]))
                        else:
                            f.write(struct.pack("<H", v))

def compare_all(src, dec, w, h, fmt, frames):
    if fmt == "yuv420p": sizes = [w*h, (w//2)*(h//2), (w//2)*(h//2)]; bpp=1
    elif fmt == "yuv422p": sizes = [w*h, (w//2)*h, (w//2)*h]; bpp=1
    elif fmt == "yuv444p": sizes = [w*h, w*h, w*h]; bpp=1
    else: sizes = [w*h*2, (w//2)*(h//2)*2, (w//2)*(h//2)*2]; bpp=2
    frame_bytes = sum(sizes)
    total_nd = 0; total_md = 0; firsts = []
    for fr in range(frames):
        off = fr * frame_bytes
        if off + frame_bytes > len(dec):
            return f"SHORTDEC dec={len(dec)} expected>={off+frame_bytes}", [], 1
        so = 0
        for ci, sz in enumerate(sizes):
            a = src[off+so: off+so+sz]; b = dec[off+so: off+so+sz]
            if bpp == 1:
                for i in range(min(len(a),len(b))):
                    d = abs(a[i]-b[i])
                    if d:
                        total_nd += 1; total_md = max(total_md, d)
                        if len(firsts) < 8: firsts.append((fr,ci,i,d))
            else:
                n = min(len(a),len(b))//2
                for i in range(n):
                    va = struct.unpack_from("<H", a, i*2)[0]
                    vb = struct.unpack_from("<H", b, i*2)[0]
                    d = abs(va-vb)
                    if d:
                        total_nd += 1; total_md = max(total_md, d)
                        if len(firsts) < 8: firsts.append((fr,ci,i,d))
            so += sz
    return (f"ndiff={total_nd} maxdiff={total_md}"), firsts, 0

def run_case(name, w, h, frames, fmt, extra, content="pattern", seed=1):
    d = os.path.join(WORK, name); os.makedirs(d, exist_ok=True)
    src = os.path.join(d, "src.yuv"); hevc = os.path.join(d, "o.hevc"); hmout = os.path.join(d, "hm.yuv")
    if content == "mandelbrot":
        ok, err = mandelbrot(src, w, h, frames, fmt)
        if not ok: return ("GENFAIL", err)
    else:
        pattern(src, w, h, frames, fmt, seed)
    infmt = {"yuv420p":"P420","yuv422p":"P422","yuv444p":"P444","yuv420p10le":"P420"}[fmt]
    args = [KVZ, "-i", src, "--input-format", infmt, "--input-res", f"{w}x{h}",
            "-n", str(frames), "--lossless", "--implicit-rdpcm", "-o", hevc] + extra
    if fmt == "yuv420p10le": args += ["--input-bitdepth", "10"]
    r = sh(args)
    if r.returncode != 0: return ("ENCFAIL", r.stderr[-400:])
    r = subprocess.run([HM, "-b", hevc, "-o", hmout], capture_output=True, text=True)
    if r.returncode != 0 or not os.path.exists(hmout):
        return ("HMFAIL", (r.stderr+r.stdout)[-400:])
    srcb = open(src,"rb").read(); hmb = open(hmout,"rb").read()
    msg, firsts, short = compare_all(srcb, hmb, w, h, fmt, frames)
    tag = "OK" if msg.startswith("ndiff=0") else "MISMATCH"
    return (tag, msg, firsts[:6], (r.stdout+r.stderr)[-150:].replace("\n"," | "))

def main():
    cases = [
        ("canon_264x130_mand", 264,130,1,"yuv420p",["-p","1","--threads","2","--owf","1"],"mandelbrot"),
        ("mand_264x130_10", 264,130,1,"yuv420p10le",["-p","1"],"mandelbrot"),
        ("mand_256_422", 256,256,1,"yuv422p",["-p","1"],"mandelbrot"),
        ("mand_256_444", 256,256,1,"yuv444p",["-p","1"],"mandelbrot"),
        ("pat_128_422", 128,128,1,"yuv422p",["-p","1"],"pattern"),
        ("pat_128_444", 128,128,1,"yuv444p",["-p","1"],"pattern"),
        ("multi3_defaultgop", 128,128,3,"yuv420p",[],"pattern"),
        ("multi3_allintra", 128,128,3,"yuv420p",["-p","1"],"pattern"),
        ("multi2_mand", 264,130,2,"yuv420p",["-p","1"],"mandelbrot"),
        ("fullsearch", 128,128,1,"yuv420p",["-p","1","--full-intra-search"],"pattern"),
        ("rd0", 128,128,1,"yuv420p",["-p","1","--rd","0"],"pattern"),
        ("rd2", 128,128,1,"yuv420p",["-p","1","--rd","2"],"pattern"),
        ("wpp", 256,256,1,"yuv420p",["-p","1","--wpp","--threads","4"],"pattern"),
        ("tiles", 256,256,1,"yuv420p",["-p","1","--tiles-width-split","128","--tiles-height-split","128"],"pattern"),
        ("pudepth", 128,128,1,"yuv420p",["-p","1","--pu-depth-intra","1-4"],"pattern"),
        ("seed7", 128,128,1,"yuv420p",["-p","1"],"pattern",7),
        ("seed11", 192,192,1,"yuv420p",["-p","1"],"pattern",11),
    ]
    fails = 0
    for c in cases:
        name = c[0]
        try:
            res = run_case(*c)
        except Exception as e:
            res = ("EXC", repr(e))
        print(f"[{res[0]}] {name}: {res[1] if len(res)>1 else ''}", flush=True)
        if res[0] != "OK":
            fails += 1
            if len(res) > 2: print("   first:", res[2])
            if len(res) > 3: print("   log:", res[3])
    print(f"\n{fails} failures / {len(cases)}")

if __name__ == "__main__":
    main()
