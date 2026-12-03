# SHVC example configurations

Two-layer spatial (1.5x, 2x) and SNR scalability, derived from the SHM-12.4 configuration files
(`encoder_*_scalable.cfg`, `layers.cfg`, `per-sequence-svc/*.cfg`). Build with `-D ENABLE_SVC=ON`.

```
TAppEncoder -c cfg/SHVC/encoder_randomaccess_scalable.cfg -c cfg/SHVC/layers.cfg -c cfg/SHVC/per-sequence/Traffic-2x.cfg \
            --InputFile_0=<base layer yuv> --InputFile_1=<enhancement layer yuv> --QP="22 22" -b str.bit
```

| File | Content | SHM counterpart |
|---|---|---|
| `layers.cfg` | VPS, layer sets, profiles, layer dependencies | `layers.cfg` |
| `encoder_intra_scalable.cfg` | all intra (add `--IntraPeriod=1`) | `encoder_intra_scalable.cfg` |
| `encoder_randomaccess_scalable.cfg` | random access, GOP 16, no MCTF | `encoder_randomaccess_scalable.cfg` |
| `encoder_randomaccess_scalable_main.cfg` | random access, GOP 16, tools of the current SHM main branch (see below) | `encoder_randomaccess_scalable.cfg` of SHM main |
| `encoder_lowdelay_P_scalable.cfg` | low delay P, GOP 4, no MCTF | `encoder_lowdelay_P_scalable.cfg` |
| `encoder_lowdelay_P_scalable_main.cfg` | low delay P, GOP 4, tools of the current SHM main branch (see below) | `encoder_lowdelay_P_scalable.cfg` of SHM main |
| `encoder_lowdelay_scalable_main.cfg` | low delay B, GOP 4, tools of the current SHM main branch (see below) | `encoder_lowdelay_scalable.cfg` of SHM main |
| `encoder_lowdelay_scalable.cfg` | low delay B, GOP 4, no MCTF | `encoder_lowdelay_scalable.cfg` |
| `per-sequence/<Seq>-<2x\|1.5x\|SNR>.cfg` | files, size, frame rate, intra period, level, QP | `per-sequence-svc/` |

- Later `-c` files override earlier ones, as in SHM. The intra period is in the per-sequence files (32 for random access); use `--IntraPeriod=1` for all intra.
- The base layer of the CTC is a downscaled file (`*_zerophase_0.9pi.yuv`); it is not part of this repository.
- QP: the JVET-AC1009 anchors use base layer QP 22, 26, 30, 34 with the enhancement layer QP equal to the base layer QP (and a second set with base QP + 2). For SNR scalability the base layer QPs are 26, 30, 34, 38 with enhancement layer QP base - 6 (and base - 4).
- Checked against the JVET-AC1009 anchors (SHM 12.1, base QP 22 to 34, enhancement layer BD-rate): random access Traffic 2x -0.01%, Kimono 1.5x +0.03%; all intra within 0.02% on the sequences tested. The low-delay configuration follows the SHM-12.4 table but has not been compared with the anchors.
- The 2x configurations of the 1080p sequences (BasketballDrive, BQTerrace, Cactus, Kimono, ParkScene) have a 960x540 base layer, which is coded as 960x544. They set `RefRegionBottomOffset : 0 2` (units of two luma samples) so that only the 540 rows are resampled, as in SHM. Without it the base layer is stretched from 544 rows and the inter-layer prediction drifts towards the bottom of the picture (about 40% more bits in the enhancement layer intra picture). Use the option for any base layer whose size is padded; there are matching `RefRegionLeftOffset`, `RefRegionTopOffset` and `RefRegionRightOffset`.
- Colour gamut scalability: add `--CGSFlag=1` (options `CGSMaxOctantDepth`, `CGSMaxYPartNumLog`, `CGSLUTBit`, `CGSAdaptC`, defaults as in SHM) to a scalable configuration. As in SHM the 3D colour mapping table is derived on every enhancement layer picture. It is sent in the PPS of the first picture and of every intra period (every frame rate pictures when all intra); in between a new PPS with the new table is sent when the table reduces the colour mapping error by more than 10% (1% when all intra). Checked against SHM main on a 2x and a 1x sequence with a colour change after 16 frames: same PPS positions, enhancement layer rate within 0.1%.
- The colour gamut scalability sequences of the CTC (BT.709/BT.2020 pairs) are not included in this repository, so there are no per-sequence files for them.
- Which SHM to compare with: the configurations here follow SHM-12.4 (JVET-AC1009 anchors). SHM main uses other QP and lambda settings: `IntraQPOffset -3` (also for the enhancement layer IRAP), a QP offset model added to the GOP table QP offsets (+0 to +3, growing with the QP), `LambdaFromQpEnable 1` (lambda 0.57*2^((QP-12)/3) for all pictures), adaptive search range and MCTF. With SHM main use `encoder_randomaccess_scalable_main.cfg`; the QPs of the pictures then agree with SHM (ParkScene 2x, 17 frames, QP 34/36: total rate within 0.03%, PSNR within 0.006 dB). Low delay (B and P) differs from SHM-12.4 by the QP offset model (all B pictures get +0 to +3 QP, +3 at QP 34) and MCTF; checked on ParkScene 2x, 14 frames, QP 34/36, B and P: all picture QPs, reference lists and PSNRs identical to SHM main, rate within 0.15% (the 12.4-style configurations equally against SHM-12.4). All intra is identical in SHM-12.4 and SHM main, so there is no separate configuration. Do not mix SHM main with the 12.4-style configuration: the picture QPs differ by up to 3.

## Option names compared with SHM

The multi-layer syntax of HM-svc comes from the MV-HEVC software, so the layer options are named differently from SHM:

| SHM | HM-svc |
|---|---|
| `NumLayers` | `NumberOfLayers` |
| `ScalabilityMask2 : 1` | `ScalabilityMask : 4` and `DependencyId : 0 1` |
| `InputFile0`, `InputFile1` | `InputFile_0`, `InputFile_1` |
| `SourceWidth0`, `SourceWidth1` (also `SourceHeight`) | `SourceWidth : "<w0> <w1>"` (a single value for SNR scalability) |
| `FrameRate0` | `FrameRate` |
| `IntraPeriod0`, `IntraPeriod1` | `IntraPeriod` |
| `QP0`, `QP1` | `QP : "<base> <enhancement>"` (also `-q`) |
| `Level0`, `Level1`, `Level2` | `Level : "<whole> <base> <enhancement>"` |
| `Profile0`, `Profile1`, `Profile2` | `Profile : "<..> <..> <..>"` |
| `RepFormatIdx0`, `RepFormatIdx1` | `LayerIdxInVpsToRepFormatIdx : "0 1"` |
| `ConformanceMode0`, `ConformanceMode1` | `ConformanceWindowMode` |
| `NumLayerSets`, `LayerSetLayerIdList1` | `VpsNumLayerSets`, `LayerIdsInSet_1` |
| `ListOfProfileTierLevelOls1` | `ProfileTierLevelIdx_1` |
| `NumSamplePredRefLayers1`, `SamplePredRefLayerIds1`, ... | `DirectRefLayers_1`, `DependencyTypes_1 : 2` |
| `RefRegionBottomOffset1` (also `Left`, `Top`, `Right`) | `RefRegionBottomOffset : "<base> <enhancement>"` (always one reference region per layer, in units of two luma samples) |
| `CrossLayerPictureTypeAlignFlag`, `CrossLayerIrapAlignFlag` | `CrossLayerPicTypeAlignedFlag`, `CrossLayerIrapAlignedFlag` |

GOP table: HM-svc rows have two extra columns after the QP offset (`QPOffsetModelOffset`, `QPOffsetModelScale`, set to 0.0 here) and end with the inter-layer reference information.
The enhancement layer uses its own rows `Frame<n>_l1`, and `FrameI_l1` for its intra random access point, which is coded as a P slice with the inter-layer reference picture.
