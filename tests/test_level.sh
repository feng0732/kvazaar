#!/bin/sh

# Tests for automatic HEVC level selection covering VBV constraints and the
# GOP decoded-picture-buffer requirement, plus consistency of explicit levels
# and the failure reported when no level fits.

set -eu${BASH+o pipefail}
. "${0%/*}/util.sh"

logfile="$(mktemp "${TMPDIR:-/tmp}/kvazaar-level.XXXXXXXXXX")"
trap 'rm -f "${logfile}"; cleanup' EXIT

# Run the encoder and record its exit status and stderr.
run_level_test() {
    expected_status="$1"
    shift

    set +e
    print_and_run kvz_execute ../src/kvazaar \
        -i "${yuvfile}" --input-res="${dimensions}" -o "${hevcfile}" "$@" \
        >"${logfile}.out" 2>"${logfile}"
    actual_status="$?"
    set -e

    if [ "${actual_status}" -ne "${expected_status}" ]; then
        printf 'Expected exit status %s but got %s for: kvazaar %s\n' \
            "${expected_status}" "${actual_status}" "$*"
        cat "${logfile}"
        return 1
    fi
}

assert_log_contains() {
    pattern="$1"
    if ! grep -q -- "${pattern}" "${logfile}"; then
        printf 'Expected log line matching "%s" but got:\n' "${pattern}"
        cat "${logfile}"
        return 1
    fi
}

# A small all-intra clip fits a low level and encodes successfully.
dimensions=320x240
prepare "${dimensions}" 4
run_level_test 0 --gop=0 --frames=4

# A VBV peak rate above every main tier level (level 6.2 allows 240 Mbit/s)
# must be reported as an unsupported configuration and fail encoder opening.
run_level_test 1 --gop=0 --frames=2 \
    --crf=30 --vbv-maxrate=900000000 --vbv-bufsize=200000000
assert_log_contains "not supported by any HEVC main tier level"
assert_log_contains "VBV peak 900000000 bits/s"

# The same peak rate with the high tier still exceeds level 6.2 high tier
# (800 Mbit/s).
run_level_test 1 --gop=0 --frames=2 --high-tier \
    --crf=30 --vbv-maxrate=900000000 --vbv-bufsize=200000000
assert_log_contains "not supported by any HEVC high tier level"

# An explicit level must be checked against the same GOP DPB requirement as
# automatic selection. The ra16 GOP signals 16 DPB buffers, while level 2.0
# allows only 8 for 320x240, so a strict --level fails.
prepare "${dimensions}" 8
run_level_test 1 --gop=16 --frames=8 --level=2.0
assert_log_contains "Level error: the GOP reference structure requires 16 decoded picture buffers"

# --force-level downgrades the conformance error to a warning and still
# encodes, matching the documented warning-vs-error behavior.
run_level_test 0 --gop=16 --frames=8 --force-level=2.0
assert_log_contains "Level warning: the GOP reference structure requires 16 decoded picture buffers"

# A VBV buffer larger than the explicit level MaxCPB is an error.
prepare "${dimensions}" 4
run_level_test 1 --gop=0 --frames=4 --level=2.0 \
    --crf=30 --vbv-maxrate=1000000 --vbv-bufsize=2000000
assert_log_contains "Level error: VBV buffer size of 2000000 bits exceeds"

cleanup
