#!/usr/bin/env python3 -I
"""Differential test: Kvazaar lossless + implicit RDPCM vs HM reference decoder.

For each case: encode source YUV with kvazaar, decode bitstream with HM
TAppDecoder, compare HM output against the source samples. Also compare
kvazaar's --debug reconstruction against the source (lossless must be exact).
"""
import os, subprocess, sys, struct, random

ROOT = "/srv/fb2/feng0732/0353-kvazaar-3-dc13ff1d"
WORK = os.path.join(ROOT, "task-work", "campaign")
KVZ = os.path.join(ROOT, "src", "kvazaar")
HM = os.path.join(ROOT, "task-work/upstream-repo/HM-src/bin/umake/gcc-13.3/x86_64/release/TAppDecoder")
FFMPEG = "/usr/bin/ffmpeg"

os.makedirs(WORK, exist_ok=True)

def run(cmd, **kw):
    return subprocess.run(cmd, capture_output=True, text=True, **kw)

def gen_pattern(path, w, h, seed, bitdepth=8):
    """Deterministic content rich in directional edges and flat regions."""
    rnd = random.Random(seed)
    if bitdepth == 8:
        maxv = 255
        with open(path, "wb") as f:
            for y in range(h):
                row = bytearray()
                for x in range(w):
                    v = (x * 3 + y * 5 + (x*x)//37 + (y*y)//53 + seed*17) & 0xff
                    # insert strong directional structures
                    if (x // 8) % 4 == 0:
                        v = (y * 7 + seed) & 0xff          # varies along y (VER)
                    if (y // 8) % 4 == 1:
                        v = (x * 7 + seed) & 0xff          # varies along x (HOR)
                    if 0 < x < w-1 and 0 < y < h-1 and (x % 16 == 0 or y % 16 == 0):
                        v = (v + 128) & 0xff               # grid edges
                    row.append(v)
                f.write(bytes(row))
            for _ in range(h//2):
                f.write(bytes([128]*(w//2)))
            for _ in range(h//2):
                f.write(bytes([128]*(w//2)))
    else:
        maxv = (1 << bitdepth) - 1
        with open(path, "wb") as f:
            for y in range(h):
                row = bytearray()
                for x in range(w):
                    v = (x*11 + y*13 + (x*x)//29 + seed*97) & maxv
                    if (x // 8) % 4 == 0:
                        v = (y * 31 + seed*7) & maxv
                    if (y // 8) % 4 == 1:
                        v = (x * 31 + seed*7) & maxv
                    row += struct.pack("<H", v)
                f.write(bytes(row))
            cw, ch = w//2, h//2
            for _ in range(ch):
                f.write(b"".join(struct.pack("<H", 512) for _ in range(cw)))
            for _ in range(ch):
                f.write(b"".join(struct.pack("<H", 512) for _ in range(cw)))

def yuv_size(w, h, bd):
    bpp = 1 if bd == 8 else 2
    return (w*h + 2*(w//2)*(h//2)) * bpp

def load(path):
    with open(path, "rb") as f: return f.read()

def compare_y(a, b, w, h, bd):
    """Compare Y planes; return (ndiff, maxdiff, first_coords)."""
    bpp = 1 if bd == 8 else 2
    ybytes = w*h*bpp
    aY, bY = a[:ybytes], b[:ybytes]
    nd = 0; md = 0; first = []
    if bd == 8:
        for i in range(min(len(aY), len(bY))):
            d = abs(aY[i]-bY[i])
            if d:
                nd += 1
                if d > md: md = d
                if len(first) < 10: first.append((i//w, i%w, aY[i], bY[i], d))
    else:
        n = min(len(aY), len(bY))//2
        for i in range(n):
            va = struct.unpack_from("<H", aY, i*2)[0]
            vb = struct.unpack_from("<H", bY, i*2)[0]
            d = abs(va-vb)
            if d:
                nd += 1
                if d > md: md = d
                if len(first) < 10: first.append((i//w, i%w, va, vb, d))
    return nd, md, first

def case(name, w, h, seed, extra_args, bd=8, content="pattern"):
    d = os.path.join(WORK, name)
    os.makedirs(d, exist_ok=True)
    src = os.path.join(d, "src.yuv")
    hevc = os.path.join(d, "out.hevc")
    recon = os.path.join(d, "recon.yuv")
    hmout = os.path.join(d, "hm.yuv")
    if content == "mandelbrot":
        pix = "yuv420p" if bd == 8 else "yuv420p10le"
        r = subprocess.run([FFMPEG, "-y", "-f", "lavfi", "-i", f"mandelbrot=size={w}x{h}:rate=1",
                 "-vframes", "1", "-pix_fmt", pix, "-f", "rawvideo", src],
                stdout=subprocess.DEVNULL, stderr=subprocess.PIPE, text=True)
    else:
        gen_pattern(src, w, h, seed, bd)
    args = [KVZ, "-i", src, "--input-res", f"{w}x{h}", "-n", "1", "-p", "1",
            "--lossless", "--implicit-rdpcm", "-o", hevc, "--debug", recon] + extra_args
    if bd != 8:
        args += ["--input-bitdepth", str(bd)]
    env = dict(os.environ)
    env["KVZ_RDPCM_LOG"] = ""  # disabled
    r = run(args, env=env)
    if r.returncode != 0:
        return ("ENCFAIL", r.stderr[-500:])
    # encoder recon vs source
    srcb = load(src); recb = load(recon) if os.path.exists(recon) else b""
    nd_r, md_r, _ = compare_y(srcb, recb, w, h, bd)
    # HM decode
    r = subprocess.run([HM, "-b", hevc, "-o", hmout], capture_output=True, text=True)
    hm_log = r.stderr + r.stdout
    if r.returncode != 0 or not os.path.exists(hmout):
        return ("HMFAIL", hm_log[-500:])
    hmb = load(hmout)
    nd, md, first = compare_y(srcb, hmb, w, h, bd)
    status = "OK" if (nd == 0 and nd_r == 0) else "MISMATCH"
    return (status, f"recon_ndiff={nd_r} recon_max={md_r} hm_ndiff={nd} hm_max={md}", first[:6],
            hm_log[-200:].replace("\n", " | "))

def main():
    cases = [
        dict(name=f"pat_{w}x{h}", w=w, h=h, seed=1, extra_args=[])
        for w,h in [(64,64),(128,128),(192,192),(256,256),(128,64),(64,128),(130,130),(48,48),(320,240)]
    ]
    for seed in [2,3,4,5]:
        cases.append(dict(name=f"pat128_seed{seed}", w=128, h=128, seed=seed, extra_args=[]))
    cases += [
        dict(name="mand128", w=128, h=128, seed=0, extra_args=[], content="mandelbrot"),
        dict(name="mand256", w=256, h=256, seed=0, extra_args=[], content="mandelbrot"),
        dict(name="mand130", w=130, h=130, seed=0, extra_args=[], content="mandelbrot"),
        dict(name="pat128_10bit", w=128, h=128, seed=1, extra_args=[], bd=10),
        dict(name="mand128_10bit", w=128, h=128, seed=0, extra_args=[], bd=10, content="mandelbrot"),
        dict(name="pat128_trdepth1", w=128, h=128, seed=1, extra_args=["--tr-depth-intra", "1"]),
        dict(name="pat128_trdepth2", w=128, h=128, seed=1, extra_args=["--tr-depth-intra", "2"]),
        dict(name="pat128_no_asm", w=128, h=128, seed=1, extra_args=["--no-cpuid"]),
        dict(name="pat256_threads1", w=256, h=256, seed=1, extra_args=["--threads", "1"]),
        dict(name="pat256_threads4", w=256, h=256, seed=1, extra_args=["--threads", "4"]),
    ]

    failures = 0
    for c in cases:
        res = case(**c)
        tag = res[0]
        extra = res[1] if len(res) > 1 else ""
        print(f"[{tag}] {c['name']}: {extra}", flush=True)
        if tag not in ("OK",):
            failures += 1
            if len(res) > 2:
                print("   first:", res[2])
            if len(res) > 3:
                print("   log:", res[3])
    print(f"\n{failures} failures / {len(cases)} cases")

if __name__ == "__main__":
    main()
