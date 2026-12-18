# Cameras (Spectra 580 ISP and Inner Under-Display Camera)

Status 2026-12-18: **bring-up in progress (parked at a stable checkpoint)**. All 5 physical camera sensors are powered, chip-ID verified over I2C, exposed with `10/10` healthy PnP devices (`CM_PROB_NONE`), and enumerated/opened in Windows Media Foundation with zero crashes, BSODs, or GPU TDRs. The inner OLED under-display camera (UDC) self-mask on `DSI0` toggles cleanly in live Windows runs, and the Spectra 580 ISP already generates hardware streaming interrupts (`SOF`, `Epoch0`, `CAMIF_EOF`, `BUF_DONE`, and IPE `PROCESS_FRAME` ACKs), but final frame delivery to user-mode `ReadSample` is still pending (`0/5` frames delivered).

## Hardware map (verified from device tree and live I2C chip-ID reads)

| Camera | `CAMP_PCFG` slot | ACPI `_HID` / node | Physical sensor | 7-bit I2C addr | ID reg -> verified ID | I2C bus (`I2cMasterIndex`) | CSIPHY | MCLK (24 MHz) | Board power & reset |
| --- | --- | --- | --- | --- | --- | --- | --- | --- | --- |
| Rear Main | Slot 0 (`0x00000001`) | `QCOM1A26` / `CAMS` | Sony `IMX555` | `0x1A` | `0x0016 -> 0x0555` | `CCI0 m0` (`0`) | `CSIPHY0` | `mclk0` | `s2mpb02` main LDO3/1/7/14 + BUCK2, rst `gpio136` |
| Cover Front | Slot 1 (`0x00510013`) | `QCOM1A06` / `CAMF` | Sony `IMX471` | `0x10` | `0x0016 -> 0x0471` | `CCI0 m1` (`1`) | `CSIPHY5` | `mclk2` | `s2mpb02` main LDO5/9/15 + BUCK2, rst `gpio202` + `q2qcamflt` `CSIPHY5` clock |
| Inner Screen UDC | Slot 2 (`0x00350013`, `FaceAuth=0`) | `QCOM1A99` / `CAMI` | Sony `IMX374` | `0x1A` | `0x0016 -> 0x0374` | QUP SE6 (`5`, virtualized) | `CSIPHY3` | `mclk3` | `s2mpb02_sub` LDO3/7/13 + `pca953x@22` pin 21 + inner OLED `DSI0` self-mask |
| Rear Telephoto | Slot 3 (`0x00240001`) | `QCOM1ACE` / `CAMT` | Hynix `HI1337` | `0x21` | `0x0716 -> 0x1337` | QUP SE11 (`4`, virtualized) | `CSIPHY2` | `mclk0` | `s2mpb02` main BUCK1/2 + LDO6/17 + `gpio116`, rst `gpio93` |
| Rear Ultrawide | Slot 4 (`0x00420001`) | `QCOM1ACF` / `CAMU` | Sony `IMX258` | `0x1A` | `0x0016 -> 0x0258` | `CCI1 m0` (`2`) | `CSIPHY4` | `mclk1` | `s2mpb02` main LDO4/6/12 + BUCK2, rst `gpio106` + `q2qcamflt` `CSIPHY4` clock |

## Architecture

1. **SM8350 `cam_cc` clock controller fix (`drivers/tools/make_pep_camcc.py`):**
   - The reference Lahaina PEP (`qcpep8350.sys`) ships with SC8280XP `cam_cc` register offsets and MMSS_NOC/GEM_NOC QoS tables that hang or fault on SM8350.
   - 100 `.data` table corrections align GDSCs (`cam_cc_titan_top_gdsc`, `cam_cc_ife_2_gdsc`), PLL5/PLL6 bases, 49 branch CBCR/BCRs, 22 RCGs, and clock muxes against SM8350 (`lahaina-camcc-v2`).

2. **ACPI topology (`uefi/acpi/ssdt/SSDT-Q2QCAMP.asl`, `SSDT-Q2QCAM3.asl` in daily UEFI `cam3` `4918dd5b`):**
   - `Q2QCAMP`: exposes `CAMP` (`QCOM1A32`) with SM8350 DT resources (`CPAS_TOP`, `CAMNOC`, `CCI0`, `CCI1`, 3 IRQs) and omits nonexistent `PML0`/`NSP0` dependencies.
   - `Q2QCAM3`: exposes `MPCS` (`QCOM1A98`, all 6 SM8350 CSIPHY windows `0x0AC6A000..0x0AC74000`), `JPGE` (`QCOM1A33`), `VFE0` (`QCOM1A25`, 23 SM8350 DT IRQs, `_CCA=0`, without the conflicting `GpioInt 0x70` because `gpio112` is `CCI1 SCL` on Fold3), and all 5 sensor nodes (`CAMS`, `CAMF`, `CAMU`, `CAMT`, `CAMI`) with `_PLD`.

3. **Platform upper filter (`drivers/src/q2qcamflt`):**
   - Intercepts `IOCTL 0x002326A7` on `ACPI\QCOM1A32` to wrap `PrivateControl`.
   - Provides reference-counted power sequencing for `s2mpb02` main/sub PMICs, `pca953x@22` pin 21, and GPIO resets, directly enables SM8350 `CSIPHY4`/`CSIPHY5` clocks missing from PEP, emulates virtual I2C masters `4` (Tele) and `5` (Inner UDC, sending `IMX374`'s 341-register MCU SRAM writes individually without burst coalescing), and signals `Q2qA660Pnp\Live\UdcMaskActive`.

4. **Display KMD AVStream child & Inner OLED UDC self-mask (`drivers/src/q2qa660` `h4r6e11tp2cam`):**
   - Built strictly additively on `h4r6e11tp2` (WDDM 2.4 Task Manager GPU temperature/clock and external HDMI fixes unchanged), opt-in behind `Parameters\Q2qAvsChild` and `Parameters\Q2qUdcMask`:
     - Enumerates a `TypeOther` child (`VIDEO\QCOM_AVStream_8350`) and serves `SCB_DXM_INTERFACE` (`{93042446-...}`) for `qccamavs8350.sys`.
     - Polls `Live\UdcMaskActive` at `PASSIVE_LEVEL` under `Q2qBrLock` and transmits the Samsung S6E3XA2 `DSI0` (`0x0AE94000`) UDC self-mask packets (`F0 5A 5A`, `7A 05 00 00 00` on / `02` off, `F0 A5 A5`), opening the transparent OLED window over `IMX374` while active and restoring normal pixels on close.

5. **Titan 580 ISP runtime shim & host package builders (`drivers/src/q2qisp580`, `tools/camera/`):**
   - `q2qisp580.c` compiles to a zero-relocation, zero-import `.q2q` section with 26 ARM64 trampolines injected into `qccamisp8350.sys`, translating Titan 480 (SC8280XP) MMIO bases, VFE580/CSID580 IRQs, per-PHY bus client dimensions (`0x3000..0x3002`, `0x3013..0x3015`), Dual-IFE Master `PP_CLC_CAMIF` sync on `IFE0`, and HFI `PROCESS_FRAME` descriptors to Titan 580 (SM8350).
   - `tools/camera/build_q2qcam_sensormodules.py` converts vendor `Parameter Parser V2.0.0` sensor modules (`1910091319 -> 1909111339`), while `build_q2qcam_stage3_aeob.py` and `build_q2qcam_stage3_pkgs.py` generate the 15 Fold3 AeoB blobs (zeroing nonexistent Kona MMIO ranges and pinning `IRS[14] = 0x9B800000 / 0x500000`), patch `MPCS` for 6 CSIPHYs + `>1.5 Gbps` D-PHY (`IMX374`), and extend `qccamavs8350.sys` to expose all 5 cameras under `KSCATEGORY_VIDEO_CAMERA`.

## Verified milestones vs. remaining work

- **Verified on device (crash-free, 0 dumps, 0 TDRs, GPU/sensors/touch unaffected):**
  - All 5 sensors powered and chip-ID confirmed on I2C (`0x0555`, `0x0471`, `0x0374`, `0x1337`, `0x0258`).
  - `10/10` camera PnP devices `OK/CM_PROB_NONE`; all 5 cameras enumerated and opened via Media Foundation (`ActivateObject`, `MFCreateSourceReader`, `SetCurrentMediaType` all return `S_OK`).
  - Inner OLED UDC self-mask verified live on `DSI0` (`UdcMaskApplied` `0 -> 1 -> 0` synchronized with `CAM[0]`).
  - **Cover Front (`IMX471`, Single-IFE `IFE2`):** receives `SOF`, `Epoch0`, `CAMIF_EOF`, `BUF_DONE` on all 3 bus composite groups (`composite1`, `composite3`, `composite5`), and 26 `HFI_MSG_IPEBPS_ASYNC_COMMAND_ACK` completions for `IPE_PROCESS_FRAME`.
  - **Rear Dual-IFE (`IMX555` / `HI1337` / `IMX258`, `IFE0` + `IFE1`):** receives `IFE0 Got SOF`, synchronized `IFE0`/`IFE1` `Epoch0` and `CAMIF_EOF`, and `IFE0` `composite1` `BUF_DONE`.
- **Remaining work when resuming:**
  1. **Single-IFE (`IMX471`, closest to video):** trace why `IPENode` / `QcDeviceMFT8350` does not complete buffer return to `COutPin` after `IPE_PROCESS_FRAME` ACK (metadata/stats parser or output buffer hand-off) to get the first `FRAME_OK` in `ReadSample`.
  2. **Dual-IFE rear cameras (`IMX555`, `HI1337`, `IMX258`):** finish `composite3`/`composite5` (FULL/DISP/DS) `BUF_DONE` across Dual-IFE `IFE0`+`IFE1` striping/tiling and apply the same IPE output completion fix.
  3. **Inner Screen UDC (`IMX374`):** confirm `CSIPHY3` `SOF`/`EOF` after the uncoalesced MCU SRAM initialization and `>1.5 Gbps` D-PHY fix, complete `IFE` capture, and tune color/white balance through the OLED window.
