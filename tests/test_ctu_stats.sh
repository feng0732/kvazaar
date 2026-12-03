#!/bin/sh

# Per-CTU statistics output (--stats-file-prefix).
#
# The statistics must follow the actual coding configuration and in
# particular must work when rate control is disabled. Enabling them must not
# change the reconstruction or the bitstream.

set -eu
. "${0%/*}/util.sh"

# Prefix and names of the four statistics files.
stats_prefix="$(mktemp "${TMPDIR:-/tmp}/kvazaar.stats.XXXXXXXXXX")"
stats_files="bits.txt dist.txt qp.txt lambda.txt"

cleanup_stats() {
    for suffix in ${stats_files}; do
        rm -f "${stats_prefix}${suffix}"
    done
    rm -f "${stats_prefix}"
}
trap cleanup_stats EXIT

check_stats_files() {
    for suffix in ${stats_files}; do
        if [ ! -s "${stats_prefix}${suffix}" ]; then
            echo "Expected non-empty statistics file ${stats_prefix}${suffix}"
            exit 1
        fi
    done
}

# Rate control disabled: this used to crash because the rate control data
# holding the statistics files was never allocated.
prepare 264x130 3
kvz_execute ../src/kvazaar -i "${yuvfile}" --input-res=264x130 \
    -o "${hevcfile}" --stats-file-prefix="${stats_prefix}"
check_stats_files

# Every statistics frame starts with a "poc width height" header followed by
# height rows of width values, matching the CTUs that were coded.
for suffix in ${stats_files}; do
    awk '
    {
        if (NF == 3) {
            width = $2; height = $3; rows = 0;
        } else {
            if (NF != width) { exit 1; }
            rows++;
            if (rows == height) { width = 0; rows = 0; }
        }
    }
    END { if (width != 0 || rows != 0) exit 1; }
    ' "${stats_prefix}${suffix}"
done

# Enabling statistics must not change the bitstream.
kvz_execute ../src/kvazaar -i "${yuvfile}" --input-res=264x130 \
    -o "${stats_prefix}.ref.hevc"
cmp -s "${hevcfile}" "${stats_prefix}.ref.hevc" || {
    echo "Enabling statistics changed the bitstream"
    exit 1
}
rm -f "${stats_prefix}.ref.hevc"

# The statistics also have to work with each rate control algorithm and with
# adaptive quantization, whose adjusted QP and lambda are reported.
for extra in \
    "--bitrate=500000 --rc-algorithm=lambda" \
    "--bitrate=500000 --rc-algorithm=abr" \
    "--vaq=5"
do
    prepare 264x130 3
    kvz_execute ../src/kvazaar -i "${yuvfile}" --input-res=264x130 \
        -o "${hevcfile}" ${extra} --stats-file-prefix="${stats_prefix}"
    check_stats_files
done

