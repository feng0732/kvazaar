#!/usr/bin/env python3 -I
import sys, math
W, H = 128, 128
out = sys.argv[1] if len(sys.argv) > 1 else "/tmp/test.yuv"
with open(out, "wb") as f:
    # Y plane: mix of vertical stripes (favor VER mode 26), horizontal
    # stripes (favor HOR mode 10), gradients and edges
    for y in range(H):
        row = bytearray()
        for x in range(W):
            # vertical stripes: value depends on x -> vertical prediction
            # (mode 26 propagates top-down? no: stripes varying with x are
            # predicted by horizontal mode from left). Use several patterns.
            v = 128
            if 16 <= x < 48:
                v = 40 + (x - 16) * 6          # horizontal gradient along x
            elif 48 <= x < 64:
                v = 200                         # vertical stripe block
            elif 64 <= x < 96:
                v = 60 + (y - 0) * 0
                v = (30 + y * 3) & 0xff         # gradient along y
            elif 96 <= x < 112:
                v = 10 + ((x * 7 + y * 13) & 63)  # texture
            else:
                v = (x * 2 + y) & 0xff
            row.append(max(0, min(255, v)))
        f.write(bytes(row))
    # Cb, Cr planes (4:2:0)
    for _ in range(H // 2):
        f.write(bytes([128] * (W // 2)))
    for _ in range(H // 2):
        f.write(bytes([128] * (W // 2)))
print("wrote", out, W, H)
