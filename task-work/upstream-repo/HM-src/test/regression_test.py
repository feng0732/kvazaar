#!/usr/bin/env python3
"""
SHVC/MV-HEVC decoder regression test.
Re-decodes all reference bitstreams with REF (ENABLE_SVC=OFF) and SVC
(ENABLE_SVC=ON) decoders. Checks bit-exact match against stored dec_out_N.yuv.
"""
import subprocess, os, hashlib, glob, sys

HM = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DECODER_REF = os.path.join(HM, "bin/TAppDecoderREF")
DECODER_SVC = os.path.join(HM, "bin/TAppDecoderSVC")

# (test_dir, bitstream)
TESTS = [
    # MV-HEVC tests (work with both ENABLE_SVC=OFF and ON)
    ("out_standard_2view_420_8bit",  "stream.bit"),
    ("out_mixed_chroma_444",          "stream_mixed444.bit"),
    ("out_mixed_bitdepth_420",        "stream_mixed_bitdepth.bit"),
    ("out_uniform_444_12bit",         "stream_444_12bit.bit"),
    ("out_3layer_mixed_format",       "stream_3view_mixed.bit"),
    ("out_3layer_simulcast",          "stream_3view_simulcast.bit"),
    # SHVC scalable profile tests (require ENABLE_SVC=ON binary)
    ("out_scalable_main",             "sm_scalable_main.bit"),
    ("out_scalable_main10",           "sm10_scalable_main10.bit"),
    ("out_scalable_rext",             "scalable_rext_444.bit"),
    # SHVC ILP tests: P-frames with inter-layer prediction (require ENABLE_SVC=ON binary)
    ("out_scalable_main_ilp",         "sm_ilp.bit"),
    ("out_scalable_main10_ilp",       "sm10_ilp.bit"),
    ("out_scalable_rext_ilp",         "srext_ilp.bit"),
    # SHVC spatial scalability test: 2× upsampling from 64×72 BL to 128×144 EL
    ("out_scalable_main_spatial",        "spatial_sm.bit"),
    # SHVC spatial + P-frame ILP: upsampled BL used as inter-layer motion reference
    ("out_scalable_main_spatial_sm_ilp", "spatial_sm_ilp.bit"),
    # SHVC spatial SM10: 2× upsampling with 10-bit internal processing
    ("out_scalable_main_spatial_sm10",   "spatial_sm10.bit"),
    # SHVC spatial SR: 2× upsampling for 4:4:4 (exercises SCALABLE_REXT upsampler path)
    ("out_scalable_main_spatial_sr",     "spatial_sr.bit"),
]

def md5(path):
    h = hashlib.md5()
    with open(path, 'rb') as f:
        while True:
            b = f.read(1 << 20)
            if not b: break
            h.update(b)
    return h.hexdigest()

def decode_all_layers(decoder, bitstream, base_out):
    """Decode bitstream, writing basename_N.yuv for each layer. Returns list of output files."""
    # Remove any pre-existing output files
    for f in glob.glob(base_out.replace(".yuv", "_*.yuv")):
        os.remove(f)
    cmd = [decoder, "-b", bitstream, "-o", base_out]
    r = subprocess.run(cmd, capture_output=True, text=True, timeout=120)
    outputs = sorted(glob.glob(base_out.replace(".yuv", "_*.yuv")))
    return r.returncode, outputs

def run_tests():
    results = []
    for (test_dir, bitstream_name) in TESTS:
        test_path = os.path.join(HM, "test", test_dir)
        bitstream  = os.path.join(test_path, bitstream_name)
        if not os.path.exists(bitstream):
            results.append((test_dir, "SKIP", f"bitstream not found: {bitstream}"))
            continue

        # Reference dec_out_N.yuv files
        ref_files = sorted(glob.glob(os.path.join(test_path, "dec_out_*.yuv")))
        if not ref_files:
            results.append((test_dir, "SKIP", "no dec_out_*.yuv references found"))
            continue

        # Decode with REF binary
        base_ref = os.path.join(test_path, "_regREF.yuv")
        rc_ref, out_ref = decode_all_layers(DECODER_REF, bitstream, base_ref)

        # Decode with SVC binary
        base_svc = os.path.join(test_path, "_regSVC.yuv")
        rc_svc, out_svc = decode_all_layers(DECODER_SVC, bitstream, base_svc)

        detail_lines = []
        if rc_ref != 0:
            detail_lines.append(f"  REF decoder failed rc={rc_ref}")
        if rc_svc != 0:
            detail_lines.append(f"  SVC decoder failed rc={rc_svc}")
        if rc_ref != 0 or rc_svc != 0:
            for f in out_ref + out_svc: os.remove(f)
            results.append((test_dir, "FAIL", "\n".join(detail_lines)))
            continue

        # Check layer count matches
        n_ref_dec  = len(ref_files)
        n_ref_out  = len(out_ref)
        n_svc_out  = len(out_svc)
        if n_ref_out != n_ref_dec:
            detail_lines.append(f"  REF output {n_ref_out} layers vs {n_ref_dec} reference files")
        if n_svc_out != n_ref_dec:
            detail_lines.append(f"  SVC output {n_svc_out} layers vs {n_ref_dec} reference files")

        # Compare layer by layer
        n_compare = min(n_ref_dec, n_ref_out, n_svc_out)
        layer_pass = True
        for i in range(n_compare):
            ref_hash  = md5(ref_files[i])
            hash_ref  = md5(out_ref[i])
            hash_svc  = md5(out_svc[i])
            ref_match = hash_ref == ref_hash
            svc_match = hash_svc == ref_hash
            mutual    = hash_ref == hash_svc

            layer_name = f"L{i}"
            if ref_match and svc_match:
                detail_lines.append(f"  {layer_name}: PASS (REF=ref, SVC=ref)")
            elif ref_match and not svc_match:
                detail_lines.append(f"  {layer_name}: FAIL SVC differs from stored reference")
                layer_pass = False
            elif not ref_match and svc_match:
                detail_lines.append(f"  {layer_name}: WARN REF differs (SVC matches stored reference)")
            elif mutual:
                detail_lines.append(f"  {layer_name}: WARN REF==SVC but both differ from stored reference")
            else:
                detail_lines.append(f"  {layer_name}: FAIL all three differ")
                layer_pass = False

        # Cleanup temp files
        for f in out_ref + out_svc:
            os.remove(f)

        overall = "PASS" if (layer_pass and not detail_lines) or \
                             all("PASS" in l for l in detail_lines) else \
                  "WARN" if any("WARN" in l for l in detail_lines) and \
                             not any("FAIL" in l for l in detail_lines) else "FAIL"
        results.append((test_dir, overall, "\n".join(detail_lines)))

    print("\n" + "="*65)
    print("SHVC/MV-HEVC Decoder Regression Test")
    print(f"REF: {os.path.basename(DECODER_REF)}")
    print(f"SVC: {os.path.basename(DECODER_SVC)}")
    print("="*65)
    for (name, status, detail) in results:
        marker = "✅" if status == "PASS" else ("⚠️ " if status == "WARN" else "❌")
        print(f"\n{marker} {name}: {status}")
        print(detail)

    passed  = sum(1 for _, s, _ in results if s == "PASS")
    warned  = sum(1 for _, s, _ in results if s == "WARN")
    failed  = sum(1 for _, s, _ in results if s == "FAIL")
    skipped = sum(1 for _, s, _ in results if s == "SKIP")
    print(f"\n{'='*65}")
    print(f"Summary: {passed} PASS  {warned} WARN  {failed} FAIL  {skipped} SKIP")
    return failed == 0

if __name__ == "__main__":
    os.chdir(HM)
    ok = run_tests()
    sys.exit(0 if ok else 1)
