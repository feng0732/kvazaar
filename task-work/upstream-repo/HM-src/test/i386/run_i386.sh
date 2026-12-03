#!/bin/bash
# Build HM for 32-bit x86 (linux/386) in Docker and check SIMD vs scalar bit-exactness.
# Run from anywhere:  bash test/i386/run_i386.sh
# Emulated on Apple silicon, so the build takes a while. Nothing is written into the HM tree.
set -euo pipefail
HM="$(cd "$(dirname "$0")/../.." && pwd)"

docker run --rm --platform linux/386 -v "$HM":/hm:ro i386/debian:bookworm-slim bash -c '
set -euo pipefail
apt-get update -qq
apt-get install -y -qq build-essential cmake ninja-build python3 python3-numpy libssl-dev >/dev/null
echo "arch: $(uname -m), $(getconf LONG_BIT)-bit"

mkdir -p /work && cd /work
cp -r /hm/CMakeLists.txt /hm/cmake /hm/compat /hm/source /hm/cfg . 2>/dev/null || cp -r /hm/CMakeLists.txt /hm/source /hm/cfg .

# SIMD build: -msse2 defines __SSE2__ so VECTOR_CODING__* turn on. Scalar build: no SSE2 -> VECTOR_CODING=0.
build() {  # $1=name  $2=extra flags
  cmake -S . -B build_$1 -G Ninja -DCMAKE_BUILD_TYPE=Release -DHIGH_BITDEPTH=ON \
        -DCMAKE_CXX_FLAGS="-m32 $2" -DCMAKE_C_FLAGS="-m32 $2" >/dev/null
  ninja -C build_$1 TAppEncoder TAppDecoder 2>&1 | tail -2
  mkdir -p bin_$1
  for a in TAppEncoder TAppDecoder; do cp "$(find . -path ./bin_$1 -prune -o -type f -name $a -perm -u+x -newer build_$1/build.ninja -print | head -1)" bin_$1/; done
}
# Same x87 floating point in both builds, so only the integer SIMD kernels differ. The scalar build must use
# HM_DISABLE_SIMD: the project adds -msse4.1, which switches SSE2 back on even after -mno-sse2.
build simd "-mfpmath=387"

# Direct kernel test (SAD/SSE/HAD against C references, every width and bit depth up to 16) on the 32-bit SIMD build (before the scalar build reuses the output dir).
echo "--- kernel test (32-bit SIMD build)"
python3 /hm/test/i386/build_kernel_test.py build_simd /work/kt_simd || { echo "KERNEL TEST FAILED"; exit 1; }
echo "--- interpolation filter test (32-bit SIMD build)"
python3 /hm/test/i386/build_kernel_test.py build_simd /work/it_simd interp_test.cpp TComInterpolationFilter.cpp || { echo "INTERPOLATION TEST FAILED"; exit 1; }
build scalar "-DHM_DISABLE_SIMD=1 -mfpmath=387"

python3 /hm/test/i386/gen_yuv.py /work
fail=0
for bd in 10 12 16; do
  for v in simd scalar; do
    python3 /hm/test/i386/mkcfg.py /hm/cfg/MV-HEVC/baseCfg_2view.cfg /work $v $bd
    ( time ./bin_$v/TAppEncoder -c /work/$v$bd.cfg > /work/$v$bd.log 2>&1 ) 2> /work/$v$bd.time || { echo "encode failed: $v $bd"; tail -5 /work/$v$bd.log; fail=1; }
  done
  a=$(md5sum < /work/simd$bd.bit); b=$(md5sum < /work/scalar$bd.bit)
  ./bin_simd/TAppDecoder -b /work/simd$bd.bit -o /work/dec$bd.yuv > /work/dec$bd.log 2>&1 || true
  hashok=$(grep -c "OK" /work/dec$bd.log || true); hashbad=$(grep -ci "MISMATCH" /work/dec$bd.log || true)
  if [ "$a" = "$b" ]; then r=BIT-EXACT; else r=DIFFERENT; fail=1; fi
  echo "bd=$bd  $r  decode-hash OK=$hashok MISMATCH=$hashbad  simd:$(grep real /work/simd$bd.time) scalar:$(grep real /work/scalar$bd.time)"
done
exit $fail
'
