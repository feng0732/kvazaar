import sys
import numpy as np

# Synthetic 4:2:0 sequences (8 frames, 128x96, moving gradient + noise) as 16-bit little-endian samples.
out_dir = sys.argv[1]
rng = np.random.default_rng(1)
W, H, F = 128, 96, 8
for bd in (10, 12, 16):
    cw, ch = (W, H) if bd == 16 else (W // 2, H // 2)   # 16-bit uses 4:4:4
    mx = (1 << bd) - 1
    yy, xx = np.mgrid[0:H, 0:W]
    buf = bytearray()
    for f in range(F):
        base = (((xx + f * 2) * 7 + (yy + f) * 5) % 256) / 255 * mx * 0.8
        y = np.clip(base + rng.normal(0, mx * 0.02, (H, W)), 0, mx).astype('<u2')
        c = np.clip(mx / 2 + rng.normal(0, mx * 0.01, (2, ch, cw)), 0, mx).astype('<u2')
        buf += y.tobytes() + c[0].tobytes() + c[1].tobytes()
    open(f'{out_dir}/in{bd}.yuv', 'wb').write(buf)
