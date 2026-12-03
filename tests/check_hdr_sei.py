#!/usr/bin/env python3
"""Check HDR static metadata SEI in a Kvazaar-produced HEVC stream.

Used by tests/test_hdr_metadata.sh. Parses Annex-B NAL units and the
mastering display colour volume (SEI type 137) and content light level
information (SEI type 144) messages.

The HEVC SEI carries the three display primary pairs in green, blue, red
wire order (see FFmpeg's h2645_sei.c mapping {2,0,1}); this checker
verifies both the wire order and the natural red/green/blue values that
a standards-aware receiver reports.

Usage: check_hdr_sei.py present <file.hevc>
       check_hdr_sei.py absent  <file.hevc>
"""

import struct
import sys


def split_nals(data):
    """Yield (nal_type, rbsp_bytes) for every Annex-B NAL unit."""
    starts = []
    i = 0
    n = len(data)
    while i < n - 3:
        if data[i] == 0 and data[i + 1] == 0:
            if data[i + 2] == 1:
                starts.append((i, 3))
                i += 3
                continue
            if data[i + 2] == 0 and i + 3 < n and data[i + 3] == 1:
                starts.append((i, 4))
                i += 4
                continue
        i += 1

    for idx, (pos, sc_len) in enumerate(starts):
        end = starts[idx + 1][0] if idx + 1 < len(starts) else n
        nal = data[pos + sc_len:end].rstrip(b"\x00")
        if len(nal) < 2:
            continue
        nal_type = (nal[0] >> 1) & 0x3F
        yield nal_type, unescape_epb(nal)


def unescape_epb(nal):
    """Remove emulation prevention bytes (0x03 after 00 00)."""
    out = bytearray()
    j = 0
    while j < len(nal):
        if (j + 2 < len(nal) and nal[j] == 0 and nal[j + 1] == 0
                and nal[j + 2] == 3):
            out.append(0)
            out.append(0)
            j += 3
        else:
            out.append(nal[j])
            j += 1
    return bytes(out)


def read_sei_messages(rbsp):
    """Return list of (payload_type, payload_bytes) from an SEI RBSP."""
    messages = []
    p = 2  # skip the two NAL header bytes
    n = len(rbsp)
    while p < n:
        payload_type = 0
        while p < n and rbsp[p] == 0xFF:
            payload_type += 255
            p += 1
        if p >= n:
            break
        payload_type += rbsp[p]
        p += 1

        payload_size = 0
        while p < n and rbsp[p] == 0xFF:
            payload_size += 255
            p += 1
        if p >= n:
            break
        payload_size += rbsp[p]
        p += 1

        payload = rbsp[p:p + payload_size]
        p += payload_size
        messages.append((payload_type, payload))

        # rbsp_trailing_bits starts with a 1 bit (byte 0x80).
        if p < n and rbsp[p] == 0x80:
            break
    return messages


def parse_mastering(payload):
    assert len(payload) == 24, "type 137 payload must be 24 bytes"
    coords = struct.unpack(">8H", payload[:16])
    max_lum, min_lum = struct.unpack(">II", payload[16:24])
    # Wire order is G, B, R.
    wire = {
        "green": coords[0:2],
        "blue": coords[2:4],
        "red": coords[4:6],
        "white": coords[6:8],
        "max_lum_coded": max_lum,
        "min_lum_coded": min_lum,
    }
    # Map back to natural RGB as a standard receiver does (mapping {2,0,1}).
    rgb = {
        "red": coords[4:6],
        "green": coords[0:2],
        "blue": coords[2:4],
    }
    return wire, rgb


def main():
    if len(sys.argv) != 3 or sys.argv[1] not in ("present", "absent"):
        print(__doc__)
        return 2
    mode, path = sys.argv[1], sys.argv[2]
    data = open(path, "rb").read()

    mastering = []
    content_light = []
    irap_count = 0
    for nal_type, rbsp in split_nals(data):
        if nal_type in (19, 20, 21):
            irap_count += 1
        if nal_type not in (39, 40):
            continue
        for pt, pl in read_sei_messages(rbsp):
            if pt == 137:
                mastering.append(pl)
            elif pt == 144:
                content_light.append(pl)

    if mode == "absent":
        if mastering or content_light:
            print("FAIL: expected no HDR SEI, found %d type-137 and %d "
                  "type-144 messages" % (len(mastering), len(content_light)))
            return 1
        print("OK: no HDR static metadata SEI in %s" % path)
        return 0

    # mode == present
    failures = []
    if not mastering:
        failures.append("no mastering display (137) SEI found")
    if not content_light:
        failures.append("no content light (144) SEI found")

    if mastering:
        wire, rgb = parse_mastering(mastering[0])
        expected_wire = {
            "green": (8500, 39850),
            "blue": (6550, 2300),
            "red": (35400, 14600),
            "white": (15635, 16450),
            "max_lum_coded": 10000000,
            "min_lum_coded": 100,
        }
        for key, expected in expected_wire.items():
            if wire[key] != expected:
                failures.append("wire %s = %r, expected %r"
                                % (key, wire[key], expected))
        expected_rgb = {
            "red": (35400, 14600),
            "green": (8500, 39850),
            "blue": (6550, 2300),
        }
        for key, expected in expected_rgb.items():
            if rgb[key] != expected:
                failures.append("receiver RGB %s = %r, expected %r"
                                % (key, rgb[key], expected))
        print("Mastering display (receiver RGB, 1/50000 chromaticity, "
              "1/10000 cd/m^2 luminance):")
        for c in ("red", "green", "blue"):
            x, y = rgb[c]
            print("  %-6s (%d/50000 = %.4f, %d/50000 = %.4f)"
                  % (c, x, x / 50000.0, y, y / 50000.0))
        print("  white  (%d/50000, %d/50000)"
              % (rgb["white"][0] if "white" in rgb else wire["white"][0],
                 wire["white"][1]))
        print("  maxL=%d/10000 = %.4f cd/m^2, minL=%d/10000 = %.4f cd/m^2"
              % (wire["max_lum_coded"], wire["max_lum_coded"] / 10000.0,
                 wire["min_lum_coded"], wire["min_lum_coded"] / 10000.0))

    if content_light:
        max_cll, max_fall = struct.unpack(">2H", content_light[0][:4])
        print("Content light: MaxCLL=%d cd/m^2, MaxFALL=%d cd/m^2"
              % (max_cll, max_fall))
        if (max_cll, max_fall) != (1000, 400):
            failures.append("content light = (%d,%d), expected (1000,400)"
                            % (max_cll, max_fall))

    # The static metadata must be repeated at every random access point.
    if irap_count == 0:
        failures.append("no IRAP NAL units found")
    if len(mastering) != irap_count:
        failures.append("mastering SEI count %d != IRAP count %d "
                        "(metadata not repeated at every random access point)"
                        % (len(mastering), irap_count))
    if len(content_light) != irap_count:
        failures.append("content light SEI count %d != IRAP count %d"
                        % (len(content_light), irap_count))
    print("IRAP NALs: %d, mastering SEI copies: %d, content light SEI "
          "copies: %d" % (irap_count, len(mastering), len(content_light)))

    if failures:
        for f in failures:
            print("FAIL: " + f, file=sys.stderr)
        return 1
    print("OK: HDR static metadata SEI is standard-correct and repeated "
          "at every IRAP in %s" % path)
    return 0


if __name__ == "__main__":
    sys.exit(main())
