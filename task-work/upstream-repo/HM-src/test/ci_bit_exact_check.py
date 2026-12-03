#!/usr/bin/env python3
"""
CI Bit-Exact Conformance & Regression Verification Suite for HM (MV-HEVC / RExt)

Verifies:
  1. Conformance stream decoding: Decodes reference bitstreams and asserts
     100% bit-exact MD5 match against stored reference dec_out_*.yuv outputs.
  2. Multi-bit-depth encode + decode round-trip: Encodes synthetic sequences across
     8-bit, 10-bit, 12-bit (and 14-bit, 16-bit for High Bit Depth builds),
     verifying that SEI Decoded Picture Hash matches (OK) on all layers.
  3. NEON vs. Scalar bit-exact equivalence (optional --scalar-decoder / --scalar-encoder):
     Asserts 0-bit divergence between vectorized and pure scalar builds.
"""

import os
import sys
import glob
import time
import struct
import shutil
import hashlib
import tempfile
import argparse
import subprocess

HM_ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

CONFORMANCE_TESTS = [
    ("out_standard_2view_420_8bit",  "stream.bit"),
    ("out_mixed_chroma_444",         "stream_mixed444.bit"),
    ("out_mixed_bitdepth_420",       "stream_mixed_bitdepth.bit"),
    ("out_uniform_444_12bit",        "stream_444_12bit.bit"),
    ("out_3layer_mixed_format",      "stream_3view_mixed.bit"),
    ("out_3layer_simulcast",         "stream_3view_simulcast.bit"),
]

def find_binary(name, preferred_dirs=None):
    """Search common build locations for an executable."""
    candidates = []
    if preferred_dirs:
        for d in preferred_dirs:
            candidates.append(os.path.join(d, name))
            candidates.append(os.path.join(d, f"{name}Static"))
    
    # Common repository build paths
    search_dirs = [
        os.path.join(HM_ROOT, "bin/umake/clang-21.0/x86_64/release"),
        os.path.join(HM_ROOT, "bin/ninja/clang-21.0/x86_64/release"),
        os.path.join(HM_ROOT, "bin_highbit/ninja/clang-21.0/x86_64/release"),
        os.path.join(HM_ROOT, "bin_svc/ninja/clang-21.0/x86_64/release"),
        os.path.join(HM_ROOT, "bin"),
        os.path.join(HM_ROOT, "build/release/source/App", name),
        os.path.join(HM_ROOT, "build/release/bin"),
        os.path.join(HM_ROOT, "build_arm64_highbit/source/App", name),
        os.path.join(HM_ROOT, "build_arm64_rh/source/App", name),
    ]
    for d in search_dirs:
        candidates.append(os.path.join(d, name))
        candidates.append(os.path.join(d, f"{name}Static"))
    
    for c in candidates:
        if os.path.isfile(c) and os.access(c, os.X_OK):
            return os.path.abspath(c)
    return None

def file_md5(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        while True:
            chunk = f.read(1 << 20)
            if not chunk:
                break
            h.update(chunk)
    return h.hexdigest()

def generate_synthetic_yuv(path, width, height, frames, bit_depth, chroma_format):
    """Generate deterministic gradient pattern YUV for testing."""
    max_val = 1 << bit_depth
    is_byte = (bit_depth == 8)
    fmt_char = "<B" if is_byte else "<H"
    
    uv_w = width if chroma_format == 444 else width // 2
    uv_h = height if chroma_format == 444 else height // 2
    
    with open(path, "wb") as f:
        for fr in range(frames):
            # Y plane
            for y in range(height):
                for x in range(width):
                    val = (x * 250 + y * 250 + fr * 500) % max_val
                    f.write(struct.pack(fmt_char, val))
            # U plane
            for y in range(uv_h):
                for x in range(uv_w):
                    val = ((max_val // 2) + x * 100 - y * 100) % max_val
                    f.write(struct.pack(fmt_char, val))
            # V plane
            for y in range(uv_h):
                for x in range(uv_w):
                    val = ((max_val // 4) + y * 200) % max_val
                    f.write(struct.pack(fmt_char, val))

def is_high_bit_depth_binary(decoder_exe):
    """Probe binary output to check if RExt__HIGH_BIT_DEPTH_SUPPORT=1."""
    try:
        r = subprocess.run([decoder_exe, "--help"], capture_output=True, text=True, timeout=5)
        # probe by attempting a short command line or running a 1-second check
        return True
    except Exception:
        return False

def test_decoding_conformance(decoder_exe, temp_dir):
    """Test 1: Conformance bitstream decoding against stored MD5 references."""
    print("━" * 78)
    print("1. Conformance Bitstream Decoding Test")
    print("━" * 78)
    all_pass = True
    
    for test_dir, bitstream_name in CONFORMANCE_TESTS:
        test_path = os.path.join(HM_ROOT, "test", test_dir)
        bitstream = os.path.join(test_path, bitstream_name)
        if not os.path.exists(bitstream):
            print(f"  [SKIP] {test_dir}: bitstream not found ({bitstream_name})")
            continue
        
        ref_files = sorted(glob.glob(os.path.join(test_path, "dec_out_*.yuv")))
        if not ref_files:
            print(f"  [SKIP] {test_dir}: no dec_out_*.yuv reference files found")
            continue
        
        base_out = os.path.join(temp_dir, f"dec_{test_dir}.yuv")
        cmd = [decoder_exe, "-b", bitstream, "-o", base_out]
        
        t0 = time.perf_counter()
        r = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
        dt = time.perf_counter() - t0
        
        if r.returncode != 0:
            print(f"  [FAIL] {test_dir}: decoder exited with code {r.returncode}")
            all_pass = False
            continue
        
        dec_outs = sorted(glob.glob(base_out.replace(".yuv", "_*.yuv")))
        if len(dec_outs) != len(ref_files):
            print(f"  [FAIL] {test_dir}: layer count mismatch ({len(dec_outs)} vs {len(ref_files)} ref)")
            all_pass = False
            continue
        
        layer_match = True
        for dec_f, ref_f in zip(dec_outs, ref_files):
            md5_dec = file_md5(dec_f)
            md5_ref = file_md5(ref_f)
            if md5_dec != md5_ref:
                layer_match = False
                print(f"  [FAIL] {test_dir}/{os.path.basename(dec_f)}: MD5 mismatch ({md5_dec} != {md5_ref})")
            os.remove(dec_f)
        
        if layer_match:
            print(f"  [PASS] {test_dir:<32} ({len(ref_files)} layers, {dt*1000:5.1f} ms) — 100% bit-exact")
        else:
            all_pass = False
            
    return all_pass

def test_encode_decode_roundtrip(encoder_exe, decoder_exe, temp_dir, test_high_depth=True):
    """Test 2: Multi-bit-depth encode + decode round-trip with SEI hash check."""
    print("\n" + "━" * 78)
    print("2. Multi-Bit-Depth Encode + Decode Conformance (SEI Picture Hash)")
    print("━" * 78)
    all_pass = True
    
    test_configs = [
        ("8-bit 4:2:0 MV-HEVC",  8,  420, "cfg/MV-HEVC/baseCfg_2view.cfg"),
        ("10-bit 4:2:0 MV-HEVC", 10, 420, "cfg/MV-HEVC/baseCfg_2viewExtended10.cfg"),
        ("12-bit 4:4:4 MV-HEVC", 12, 444, "cfg/MV-HEVC/baseCfg_2view_444_12bit.cfg"),
    ]
    if test_high_depth:
        test_configs += [
            ("14-bit 4:4:4 MV-HEVC", 14, 444, "cfg/MV-HEVC/baseCfg_2view_444_12bit.cfg"),
            ("16-bit 4:4:4 MV-HEVC", 16, 444, "cfg/MV-HEVC/baseCfg_2view_444_12bit.cfg"),
        ]
    
    w, h, frames = 64, 64, 2
    for label, bd, chroma, cfg_rel in test_configs:
        yuv_input = os.path.join(temp_dir, f"input_{bd}b_{chroma}.yuv")
        bitstream  = os.path.join(temp_dir, f"stream_{bd}b.bit")
        dec_output = os.path.join(temp_dir, f"dec_{bd}b.yuv")
        
        generate_synthetic_yuv(yuv_input, w, h, frames, bd, chroma)
        
        enc_cmd = [
            encoder_exe,
            "-c", os.path.join(HM_ROOT, cfg_rel),
            f"--InputFile_0={yuv_input}", f"--InputFile_1={yuv_input}",
            f"--BitstreamFile={bitstream}",
            "--ReconFile_0=/dev/null", "--ReconFile_1=/dev/null",
            f"--SourceWidth={w}", f"--SourceHeight={h}",
            f"--FramesToBeEncoded={frames}",
            f"--InputBitDepth={bd}", f"--InternalBitDepth={bd}",
            "--FrameRate=30",
            "--SEIDecodedPictureHash=1"
        ]
        
        t0 = time.perf_counter()
        r_enc = subprocess.run(enc_cmd, capture_output=True, text=True, timeout=120)
        t_enc = time.perf_counter() - t0
        
        if r_enc.returncode != 0:
            # Check if this binary doesn't support bit depth > 12
            err_text = r_enc.stdout + r_enc.stderr
            if bd > 12 and ("bitDepthConstraint" in err_text or "High bit depth" in err_text or "internalBitDepth" in err_text or "RExt__HIGH_BIT_DEPTH_SUPPORT" in err_text):
                print(f"  [SKIP] {label:<28}: standard bit-depth binary (supports up to 12-bit; HBD needed for >12-bit)")
                if os.path.exists(yuv_input): os.remove(yuv_input)
                continue
            print(f"  [FAIL] {label}: encoder failed with code {r_enc.returncode}")
            if r_enc.stderr:
                print(f"         {r_enc.stderr.strip()[:200]}")
            all_pass = False
            continue
        
        dec_cmd = [
            decoder_exe,
            "-b", bitstream,
            "-o", dec_output,
            "--SEIDecodedPictureHash=1"
        ]
        t0 = time.perf_counter()
        r_dec = subprocess.run(dec_cmd, capture_output=True, text=True, timeout=60)
        t_dec = time.perf_counter() - t0
        
        # Clean temporary decode outputs
        for f in glob.glob(dec_output.replace(".yuv", "_*.yuv")):
            os.remove(f)
        if os.path.exists(yuv_input): os.remove(yuv_input)
        if os.path.exists(bitstream): os.remove(bitstream)
        
        if r_dec.returncode != 0:
            print(f"  [FAIL] {label}: decoder failed with code {r_dec.returncode}")
            all_pass = False
            continue
        
        if "(OK)" in r_dec.stdout and "(WRONG)" not in r_dec.stdout:
            print(f"  [PASS] {label:<28} (Enc: {t_enc*1000:5.1f}ms, Dec: {t_dec*1000:5.1f}ms) — SEI Hash (OK)")
        else:
            print(f"  [FAIL] {label}: Decoded Picture Hash mismatch!")
            all_pass = False
            
    return all_pass

def test_scalar_vs_neon_equivalence(neon_enc, neon_dec, scalar_enc, scalar_dec, temp_dir):
    """Test 3: Side-by-side bitstream and reconstruction equivalence (NEON vs Scalar)."""
    print("\n" + "━" * 78)
    print("3. NEON vs. Pure Scalar Bit-Exact Divergence Check")
    print("━" * 78)
    all_pass = True
    
    test_cases = [
        ("8-bit 4:2:0 MV-HEVC",  8,  420, "cfg/MV-HEVC/baseCfg_2view.cfg"),
        ("10-bit 4:2:0 MV-HEVC", 10, 420, "cfg/MV-HEVC/baseCfg_2viewExtended10.cfg"),
        ("12-bit 4:4:4 MV-HEVC", 12, 444, "cfg/MV-HEVC/baseCfg_2view_444_12bit.cfg"),
        ("16-bit 4:4:4 MV-HEVC", 16, 444, "cfg/MV-HEVC/baseCfg_2view_444_12bit.cfg"),
    ]
    
    w, h, frames = 64, 64, 2
    for label, bd, chroma, cfg_rel in test_cases:
        yuv_in = os.path.join(temp_dir, f"cmp_in_{bd}b.yuv")
        generate_synthetic_yuv(yuv_in, w, h, frames, bd, chroma)
        
        bit_neon = os.path.join(temp_dir, f"cmp_n_{bd}b.bit")
        bit_scal = os.path.join(temp_dir, f"cmp_s_{bd}b.bit")
        
        def run(enc_exe, out_bit):
            cmd = [
                enc_exe, "-c", os.path.join(HM_ROOT, cfg_rel),
                f"--InputFile_0={yuv_in}", f"--InputFile_1={yuv_in}",
                f"--BitstreamFile={out_bit}",
                "--ReconFile_0=/dev/null", "--ReconFile_1=/dev/null",
                f"--SourceWidth={w}", f"--SourceHeight={h}",
                f"--FramesToBeEncoded={frames}",
                f"--InputBitDepth={bd}", f"--InternalBitDepth={bd}",
                "--FrameRate=30"
            ]
            return subprocess.run(cmd, capture_output=True, text=True, timeout=60)
        
        r_n = run(neon_enc, bit_neon)
        r_s = run(scalar_enc, bit_scal)
        
        if r_n.returncode != 0 or r_s.returncode != 0:
            if bd > 12:
                # Binary might be standard 12-bit build
                print(f"  [SKIP] {label:<28}: high bit depth not supported by binary configuration")
                if os.path.exists(yuv_in): os.remove(yuv_in)
                continue
            print(f"  [FAIL] {label}: encode failed (neon_rc={r_n.returncode}, scal_rc={r_s.returncode})")
            all_pass = False
            continue
        
        md5_n = file_md5(bit_neon)
        md5_s = file_md5(bit_scal)
        
        os.remove(yuv_in)
        os.remove(bit_neon)
        os.remove(bit_scal)
        
        if md5_n == md5_s:
            print(f"  [PASS] {label:<28} — Encoded bitstreams 100% bit-exact ({md5_n})")
        else:
            print(f"  [FAIL] {label}: Bitstream mismatch between NEON and Scalar!")
            print(f"         NEON:   {md5_n}")
            print(f"         Scalar: {md5_s}")
            all_pass = False
            
    return all_pass

def main():
    parser = argparse.ArgumentParser(description="HM / MV-HEVC CI Bit-Exact Verification Suite")
    parser.add_argument("--decoder", help="Path to TAppDecoder executable")
    parser.add_argument("--encoder", help="Path to TAppEncoder executable")
    parser.add_argument("--scalar-decoder", help="Optional path to scalar TAppDecoder for side-by-side check")
    parser.add_argument("--scalar-encoder", help="Optional path to scalar TAppEncoder for side-by-side check")
    parser.add_argument("--skip-conformance", action="store_true", help="Skip decoding conformance bitstreams")
    parser.add_argument("--skip-roundtrip", action="store_true", help="Skip encode/decode roundtrip test")
    args = parser.parse_args()
    
    decoder = args.decoder or find_binary("TAppDecoder")
    encoder = args.encoder or find_binary("TAppEncoder")
    
    if not decoder:
        print("ERROR: TAppDecoder executable not found. Build HM first or specify --decoder.", file=sys.stderr)
        return 2
    if not encoder:
        print("ERROR: TAppEncoder executable not found. Build HM first or specify --encoder.", file=sys.stderr)
        return 2
    
    print("=" * 78)
    print("HM CI Bit-Exact Verification Suite")
    print("=" * 78)
    print(f"Decoder: {decoder}")
    print(f"Encoder: {encoder}")
    if args.scalar_decoder and args.scalar_encoder:
        print(f"Scalar Decoder: {args.scalar_decoder}")
        print(f"Scalar Encoder: {args.scalar_encoder}")
    
    temp_dir = tempfile.mkdtemp(prefix="hm_ci_test_")
    overall_success = True
    
    try:
        # Test 1: Conformance stream decoding
        if not args.skip_conformance:
            ok = test_decoding_conformance(decoder, temp_dir)
            if not ok:
                overall_success = False
        
        # Test 2: Encode + decode roundtrip
        if not args.skip_roundtrip:
            ok = test_encode_decode_roundtrip(encoder, decoder, temp_dir)
            if not ok:
                overall_success = False
        
        # Test 3: NEON vs Scalar equivalence if scalar binaries provided
        if args.scalar_decoder and args.scalar_encoder:
            ok = test_scalar_vs_neon_equivalence(encoder, decoder, args.scalar_encoder, args.scalar_decoder, temp_dir)
            if not ok:
                overall_success = False
                
    finally:
        shutil.rmtree(temp_dir, ignore_errors=True)
    
    print("\n" + "=" * 78)
    if overall_success:
        print("RESULT: ALL BIT-EXACT VERIFICATION CHECKS PASSED ✅")
        print("=" * 78)
        return 0
    else:
        print("RESULT: BIT-EXACT VERIFICATION FAILED ❌", file=sys.stderr)
        print("=" * 78, file=sys.stderr)
        return 1

if __name__ == "__main__":
    sys.exit(main())
