#!/usr/bin/env python3
"""
SHVC encode/decode checks for HM-svc (manual use and CTest, not part of the CI pipeline).

Scalable build (-D ENABLE_SVC=ON): encodes small synthetic sequences with the example configurations
in cfg/SHVC and decodes them, verifying the SEI picture hash of every picture of both layers:
  - all intra, spatial 2x
  - random access, spatial 2x, colour gamut scalability (3D colour mapping table re-derived per picture, signalled in the PPS)
  - all intra, spatial 2x with a padded base layer (44 rows coded as 48) and a reference region offset
  - random access, GOP 16, spatial 2x, 40 frames: long enough for the temporal ID nesting rule to matter (POC 24
    references POC 8 across POC 32) and the sequence ends in the middle of a GOP
  - low delay with an intra period and DecodingRefreshType 0 (non-IRAP intra pictures), SNR scalability
  - period-4 low delay P structure whose start-up reference picture sets are larger than the GOP entries
    (the declared DPB size has to cover them)
Default build: checks that the encoder refuses a scalable configuration with a clear message.
"""

import os
import re
import sys
import argparse
import subprocess
import tempfile

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from ci_bit_exact_check import find_binary, generate_synthetic_yuv, HM_ROOT

CFG = os.path.join(HM_ROOT, "cfg", "SHVC")


def run(cmd, cwd):
    r = subprocess.run(cmd, cwd=cwd, capture_output=True, text=True)
    return r.returncode, r.stdout + r.stderr


def has_scalable_extension(encoder_exe):
    rc, out = run([encoder_exe, "-h"], None)
    m = re.search(r"ENABLE_SVC\) (yes|NO)", out)
    if not m:
        sys.exit("Cannot determine the build capabilities of " + encoder_exe)
    return m.group(1) == "yes"


def scalable_options(mode, seq_cfg, bl, el, width, height, spatial, frames, extra):
    layer_sizes = ("%d %d" % (width // 2, width), "%d %d" % (height // 2, height)) if spatial else (str(width), str(height))
    return ["-c", os.path.join(CFG, "encoder_%s_scalable.cfg" % mode) if not mode.endswith(".cfg") else mode,
            "-c", os.path.join(CFG, "layers.cfg"),
            "-c", os.path.join(CFG, "per-sequence", seq_cfg),
            "--InputFile_0=" + bl, "--InputFile_1=" + el,
            "--SourceWidth=" + layer_sizes[0], "--SourceHeight=" + layer_sizes[1],
            "--LayerIdxInVpsToRepFormatIdx=" + ("0 1" if spatial else "0 0"),
            "-f", str(frames), "--FrameRate=30", "--QP=30 28"] + extra


def encode_decode(name, encoder_exe, decoder_exe, temp_dir, options, frames):
    bit = os.path.join(temp_dir, name + ".bit")
    rc, out = run([encoder_exe] + options + ["-b", bit], temp_dir)
    if rc != 0:
        return False, "encoder failed with code %d: %s" % (rc, " | ".join(l for l in out.splitlines() if "rror" in l or "ssert" in l)[:300])
    rc, out = run([decoder_exe, "-b", bit, "-o", os.path.join(temp_dir, name + ".yuv")], temp_dir)
    ok = out.count("(OK)")
    if rc != 0:
        return False, "decoder failed with code %d: %s" % (rc, " | ".join(l for l in out.splitlines() if "rror" in l or "ssert" in l)[:300])
    if "(ERROR)" in out or "MISMATCH" in out or ok != 2 * frames:
        return False, "%d of %d picture hashes verified" % (ok, 2 * frames)
    return True, "%d picture hashes verified" % ok


def period4_low_delay_cfg(temp_dir):
    """low delay P, period 4, references -1/-5/-9/-13 and shifted variants (like a hierarchical low delay P with 4 reference pictures)"""
    text = open(os.path.join(CFG, "encoder_lowdelay_scalable.cfg")).read()
    refs = [(1, [-1, -5, -9, -13]), (2, [-1, -2, -6, -10]), (3, [-1, -3, -7, -11]), (4, [-1, -4, -8, -12])]
    rows = ["Frame%d: P %d 0 0.0 0.0 0 0 0.5 0 0 0 4 4 %s 0 0" % (n, n, " ".join(map(str, r))) for n, r in refs]
    rows.append("FrameI_l1: P 0 0 0.0 0.0 0 0 0.57 0 0 0 1 0 0 1 0 0 -1")
    rows += ["Frame%d_l1: P %d 0 0.0 0.0 0 0 0.5 0 0 0 5 4 %s 0 1 0 -1 -1" % (n, n, " ".join(map(str, r))) for n, r in refs]
    text, n = re.subn(r"(?m)^GOPSize\s*:.*\n(?:.*\n)*?(?=\n#=========== Motion Search)", "GOPSize : 4\n" + "\n".join(rows) + "\n", text, count=1)
    assert n == 1
    path = os.path.join(temp_dir, "period4_lowdelay_p.cfg")
    open(path, "w").write(text)
    return path


def test_scalable_build(encoder_exe, decoder_exe, temp_dir):
    width, height = 128, 96
    bl2, el = os.path.join(temp_dir, "bl_half.yuv"), os.path.join(temp_dir, "el.yuv")
    generate_synthetic_yuv(bl2, width // 2, height // 2, 40, 8, "420")
    generate_synthetic_yuv(el, width, height, 40, 8, "420")
    bl_padded, el_padded = os.path.join(temp_dir, "bl_padded.yuv"), os.path.join(temp_dir, "el_padded.yuv")
    generate_synthetic_yuv(bl_padded, width // 2, 44, 3, 8, "420")     # base layer height 44 is coded as 48 (reference region offset 2)
    generate_synthetic_yuv(el_padded, width, 88, 3, 8, "420")
    cases = [
        ("intra_2x",        3,  scalable_options("intra", "Traffic-2x.cfg", bl2, el, width, height, True, 3, ["--IntraPeriod=1"])),
        ("random_access_2x", 40, scalable_options("randomaccess", "Traffic-2x.cfg", bl2, el, width, height, True, 40, [])),
        ("cgs_random_access_2x", 17, scalable_options("randomaccess", "Traffic-2x.cfg", bl2, el, width, height, True, 17, ["--CGSFlag=1"])),
        ("padded_base_layer_2x", 3, scalable_options("intra", "Traffic-2x.cfg", bl_padded, el_padded, width, 88, True, 3, ["--IntraPeriod=1", "--RefRegionBottomOffset=0 2"])),
        ("low_delay_intra_period", 20, scalable_options("lowdelay", "Kimono-SNR.cfg", el, el, width, height, False, 20, ["--IntraPeriod=16"])),
        ("period4_low_delay_p", 20, scalable_options(period4_low_delay_cfg(temp_dir), "Kimono-SNR.cfg", el, el, width, height, False, 20, ["--IntraPeriod=-1"])),
    ]
    results = []
    for name, frames, options in cases:
        ok, msg = encode_decode(name, encoder_exe, decoder_exe, temp_dir, options, frames)
        print("  [%s] %-26s %s" % ("PASS" if ok else "FAIL", name, msg))
        results.append(ok)
    return all(results)


def test_default_build(encoder_exe, temp_dir):
    width, height = 128, 96
    bl2, el = os.path.join(temp_dir, "bl_half.yuv"), os.path.join(temp_dir, "el.yuv")
    generate_synthetic_yuv(bl2, width // 2, height // 2, 2, 8, "420")
    generate_synthetic_yuv(el, width, height, 2, 8, "420")
    rc, out = run([encoder_exe] + scalable_options("randomaccess", "Traffic-2x.cfg", bl2, el, width, height, True, 2, []) + ["-b", os.path.join(temp_dir, "x.bit")], temp_dir)
    ok = rc != 0 and "ENABLE_SVC" in out and "ssert" not in out
    print("  [%s] %-26s %s" % ("PASS" if ok else "FAIL", "scalable config refused", "encoder stops with a message about ENABLE_SVC" if ok else "rc=%d" % rc))
    return ok


def main():
    parser = argparse.ArgumentParser(description="SHVC encode/decode checks")
    parser.add_argument("--decoder", help="Path to TAppDecoder executable")
    parser.add_argument("--encoder", help="Path to TAppEncoder executable")
    args = parser.parse_args()
    decoder_exe = args.decoder or find_binary("TAppDecoder")
    encoder_exe = args.encoder or find_binary("TAppEncoder")
    if not decoder_exe or not encoder_exe:
        sys.exit("TAppEncoder/TAppDecoder not found, use --encoder and --decoder")
    decoder_exe, encoder_exe = os.path.abspath(decoder_exe), os.path.abspath(encoder_exe)
    scalable = has_scalable_extension(encoder_exe)
    print("SHVC checks (%s build)" % ("scalable" if scalable else "default, no scalable extension"))
    with tempfile.TemporaryDirectory() as temp_dir:
        ok = test_scalable_build(encoder_exe, decoder_exe, temp_dir) if scalable else test_default_build(encoder_exe, temp_dir)
    print("RESULT: " + ("ALL SHVC CHECKS PASSED" if ok else "SHVC CHECKS FAILED"))
    sys.exit(0 if ok else 1)


if __name__ == "__main__":
    main()
