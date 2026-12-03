#!/bin/sh

# Test HDR10 static metadata SEI (mastering display colour volume,
# payload type 137, and content light level information, payload type
# 144). Verifies that the CLI can express the metadata, that the bytes
# use the standard fixed-point units and the HEVC green/blue/red wire
# order, that the messages are repeated at every random access point,
# that the stream still decodes, and that no HDR SEI is written when
# the metadata is not configured.

set -eu

. "${0%/*}/util.sh"

if ! command -v python3 >/dev/null 2>&1; then
    echo "python3 is required for test_hdr_metadata.sh, skipping"
    exit 77
fi

checker="${0%/*}/check_hdr_sei.py"

# 48 frames with an intra period equal to the 16-frame B-GOP length
# gives three IRAP pictures (frames 0, 16 and 32), so the metadata
# must be written three times.
prepare 128x128 48

MASTER_DISPLAY='R(35400,14600)G(8500,39850)B(6550,2300)WP(15635,16450)L(10000000,100)'

print_and_run \
    kvz_execute \
    ../src/kvazaar -i "${yuvfile}" --input-res=128x128 -o "${hevcfile}" \
    --preset=ultrafast --threads=2 -p 16 \
    --master-display="${MASTER_DISPLAY}" \
    --content-light=1000,400

# Exact byte/value and IRAP-repetition checks.
print_and_run python3 "${checker}" present "${hevcfile}"

# The produced stream must decode with a standard decoder.
print_and_run ffmpeg -v error -i "${hevcfile}" -f null -

# Without HDR options the bitstream must not contain the HDR SEI.
print_and_run \
    kvz_execute \
    ../src/kvazaar -i "${yuvfile}" --input-res=128x128 -o "${hevcfile}" \
    --preset=ultrafast --threads=2 -p 16

print_and_run python3 "${checker}" absent "${hevcfile}"

print_and_run ffmpeg -v error -i "${hevcfile}" -f null -
