# q2qisp580 — Titan 580 (SM8350) Runtime Translation Shim

Position-independent, zero-relocation, zero-import ARM64 C shim compiled into a `.q2q` section appended to `qccamisp8350.sys` by [`tools/camera/build_q2qisp580.py`](../../../tools/camera/build_q2qisp580.py).

## Role

Qualcomm's reference Windows `qccamisp8350.sys` binary targets Titan 480 (SC8280XP) register layouts, while the Galaxy Z Fold3 uses Snapdragon 888 (SM8350, Titan 580). `q2qisp580.c` installs 26 ARM64 trampoline hooks inside `qccamisp8350.sys` to translate at runtime:

- VFE, CSID, BUS_WR, and CDM MMIO base addresses for `IFE0`, `IFE1`, `IFE2`, and `IFE_LITE_0`.
- Titan 580 VFE and CSID interrupt masks and status bit decoding (including `SOF`, `Epoch0`, `CAMIF_EOF`, and composite bus `BUF_DONE`).
- Exact per-PHY `0x3000..0x3002` (FULL/DS) and `0x3013..0x3015` (DISP/DS) bus client dimensions captured from `CSLIFEDevAcquireInfo`.
- Dual-IFE Master/Slave `PP_CLC_CAMIF` programming on `IFE0` for rear dual-IFE cameras.
- HFI `PROCESS_FRAME` payload translation (`Q2qHfiTranslateProcessFrame` with an `8 x 0x3F000` ring and 18-slot CDM array mapping).

See [`research/cameras.md`](../../../research/cameras.md) for verified hardware milestones and remaining capture work.
