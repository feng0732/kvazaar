import re
import sys

# usage: mkcfg.py <baseCfg_2view.cfg> <workdir> <tag> <bitdepth>
# Turns the 2-view MV-HEVC base config into a single-layer config for the given bit depth.
base_cfg, work, tag, bd = sys.argv[1:5]
base = open(base_cfg).read().splitlines()
ov = {
    "InputFile_0": f"{work}/in{bd}.yuv", "BitstreamFile": f"{work}/{tag}{bd}.bit",
    "ReconFile_0": f"{work}/{tag}{bd}.yuv", "NumberOfLayers": "1", "ViewOrderIndex": "0",
    "ViewId": "0", "VpsNumLayerSets": "1", "LayerIdsInSet_0": "0",
    "DefaultTargetOutputLayerIdc": "0", "Level": "none none",
    "Tier": "main main", "InblFlag": "0 0", "ProfileTierLevelIdx_0": "1",
    "FramesToBeEncoded": "8", "FrameRate": "30", "SourceWidth": "128", "SourceHeight": "96",
    "InputBitDepth": bd, "InternalBitDepth": bd, "OutputBitDepth": bd,
    "SEIDecodedPictureHash": "1", "IntraPeriod": "16",
}
# Profiles that can carry inter-coded video at each depth (4:2:0 has no inter RExt profile below 12-bit).
ov.update({
    "10": {"Profile": "main10 main10", "InputChromaFormat": "420", "ExtendedPrecision": "0"},
    "12": {"Profile": "main-RExt main-RExt", "InputChromaFormat": "420", "ExtendedPrecision": "0",
           "MaxBitDepthConstraint": "12 12", "MaxChromaFormatConstraint": "420 420"},
    "16": {"Profile": "main-RExt main-RExt", "InputChromaFormat": "444", "ExtendedPrecision": "1",
           "MaxBitDepthConstraint": "16 16", "MaxChromaFormatConstraint": "444 444"},
}[bd])
drop = {"InputFile_1", "ReconFile_1", "LayerIdsInSet_1", "ProfileTierLevelIdx_1",
        "DirectRefLayers_1", "DependencyTypes_1"}
out, seen = [], set()
for line in base:
    m = re.match(r"\s*(\w+)\s*:", line)
    if m:
        k = m.group(1)
        if k in drop or k.endswith("_l1"):
            continue
        if k in ov:
            out.append(f"{k}: {ov[k]}")
            seen.add(k)
            continue
    out.append(line)
out += [f"{k}: {v}" for k, v in ov.items() if k not in seen]
open(f"{work}/{tag}{bd}.cfg", "w").write("\n".join(out) + "\n")
