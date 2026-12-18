# Changelog

## 2026-12-18

- Cameras (bring-up parked at a stable checkpoint; `research/cameras.md`, `uefi/acpi/ssdt/SSDT-Q2QCAMP.asl`, `SSDT-Q2QCAM3.asl`, `drivers/src/q2qcamflt`, `drivers/src/q2qcampwr`, `drivers/src/q2qisp580`, `drivers/src/q2qa660` `h4r6e11tp2cam`, `drivers/tools/make_pep_camcc.py`, `tools/camera/`, `services/Q2qDpxDaily` `ev16`):
  - Added SM8350 (`lahaina-camcc-v2`) camera clock/GDSC/PLL/QoS patching for `qcpep8350.sys` (100 `.data` corrections) and camera ACPI SSDTs (`Q2QCAMP`, `Q2QCAM3` with 6 CSIPHYs, `JPGE`, `VFE0`, and all 5 Fold3 sensors including the inner under-display camera `CAMI`).
  - Added KMDF upper filter `q2qcamflt` for Fold3 `s2mpb02` main/sub rails, `pca953x@22` pin 21, sensor resets, direct `CSIPHY4`/`CSIPHY5` MMIO clock gating, virtual I2C masters `4` (Tele `HI1337`) and `5` (Inner UDC `IMX374`, uncoalesced MCU SRAM writes), and `Live\UdcMaskActive` signaling.
  - Extended `Q2qA660Pnp` (`h4r6e11tp2cam`, opt-in behind `Parameters\Q2qAvsChild` and `Parameters\Q2qUdcMask`) with the `VIDEO\QCOM_AVStream_8350` WDDM `TypeOther` child, `SCB_DXM_INTERFACE`, and inner OLED `DSI0` UDC self-mask packet control (verified live `0 -> 1 -> 0` synchronized with the inner camera).
  - Added position-independent Titan 580 runtime translation shim `q2qisp580` (`.q2q` section, 26 ARM64 trampolines for VFE580/CSID580 MMIO, IRQs, per-PHY bus client sizing, Dual-IFE Master `PP_CLC_CAMIF` sync, and HFI `PROCESS_FRAME` ring translation) plus host builders for `Parameter Parser V2.0.0` sensor module conversion (`1910091319 -> 1909111339`), AeoB blobs, 6-PHY/`>1.5 Gbps` `MPCS`, and 5-camera AVStream exposure.
  - Verified on device with zero crashes, BSODs, or TDRs (`Adreno 660=OK`, `sensors=2`, `10/10` camera PnP `OK`, all 5 sensors chip-ID verified over I2C and opened in Media Foundation): Cover Front (`IMX471`, `IFE2`) reaches `SOF`, `Epoch0`, `CAMIF_EOF`, `BUF_DONE` on all 3 composite groups (`composite1/3/5`), and 26 `IPE_PROCESS_FRAME` ACKs; Dual-IFE rear cameras (`IFE0`/`IFE1`) reach `SOF`, `Epoch0`, `CAMIF_EOF`, and `composite1` `BUF_DONE`. User-mode frame delivery (`ReadSample`) remains pending.
- Dual boot (`apps/woa-helper-q2q` `0.8.0-q2q`, daily UEFI `cam3` `4918dd5b`):
  - Updated `WOA Helper q2q` to `0.8.0-q2q` (`versionCode="9"`, `DAILY_UEFI_SHA = 4918dd5b` `cam3` = `rr4` + `Q2QCAMP` + `Q2QCAM3`), verified live on Android (`check`, backup of Magisk boot `2e6b41fd`, and `quickboot-pinned daily` readback `4918dd5b`).

## 2026-12-17

- GPU / KMD (`h4r6e11tp2`, `drivers/src/q2qa660`, `services/Q2qDpxDaily` `ev15`):
  - Upgraded the WDDM interface to WDDM 2.4 (`DXGKDDI_INTERFACE_VERSION_WDDM2_4`, `DXGKDDI_WDDMv2_4`) on top of `h4r6e11`, preserving all multi-posture external HDMI fixes while exposing live Adreno 660 GPU temperature and clock to Windows Task Manager (`DXGKQAITYPE_ADAPTERPERFDATA`, `DXGKQAITYPE_ADAPTERPERFDATA_CAPS` 100 °C max / 90 °C warning, `DXGKQAITYPE_NODEPERFDATA` 315–840 MHz from the DCVS governor, and `DXGKQAITYPE_GPUVERSION` `Adreno 660` / `SM8350-GMU`).
  - Added mandatory WDDM 2.4 `DxgkDdiUpdateMonitorLinkInfo`, DIRQL-safe `DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay` (handles WDDM >= 2.2 plane-disable flips on VidPN path removal without requiring MPO caps), and `q2q_engine_stop()` in `DxgkDdiUnload`.
  - Verified on device across multiple clean boots (`tp4`, `tp5`, `um33`, `ch1`, `ch2`): live Task Manager syscall probe (`D3DKMTQueryAdapterInfo` 13/61/62/63/64) reports WDDM 2.4 (`0x960`), idle 48–52 °C at 315 MHz rising to 67–89 °C at 676–840 MHz under D3D11 load, and clean external monitor hot-plug and unplug with zero BSODs, TDRs, or dumps.
- Mesa D3D10/11 UMD (`v33` -> `v34`, `gpu/mesa/q2q-mesa-chrome-perf-v33.patch`, `gpu/mesa/q2q-mesa-sandbox-esc-v34.patch`, `gpu/mesa/README.md`):
  - `v33`: `Device.cpp` (`Flush` and `DestroyDevice`) submits deferred shared-BO batches to the KMD ring via `fd_pipe_fence_submitted` without waiting for GPU completion (`TOPAZ_FLUSHSUBMIT`), and `freedreno_resource.c` (`fd_resource_q2q_rename_buffer`) computes a minimal `fd_dirty_3d_state` mask from buffer bind flags (`TOPAZ_RENAMEDIRTY`) — cutting CPU time by 55.3 % (`2.969 -> 1.328 ms/frame`, `317.9 -> 748.3 fps`, `16/16` & `36/36` pixel match).
  - `v34` (built and verified across **ARM64**, **ARM64EC / x64**, and **x86 / WOW64**): compiles the proven defaults (`TOPAZ_SYNCMAP=5`, `TOPAZ_UPDFLUSH=2`, `TOPAZ_RENAME=1`, `TOPAZ_FASTCLEAR=1`, `TOPAZ_RTVALID=1`, `TOPAZ_MERGESHARED=1`, `TOPAZ_NOMARKER=1`) directly into the UMD so sandboxed Chromium GPU processes (which cannot read `ProgramData\topaz\umd.env`) get full optimizations; replaces per-ioctl heap `calloc`/`free` in `fd_wddm.c:esc()` with a stack struct; and short-circuits three proven KMD no-op escapes (`CPU_FINI`, `MADVISE`, `SET_NAME`/`SET_METADATA`) in user mode (overridable with `TOPAZ_KNOOP=1`).
  - Verified on device across `prf1`, `prf2`, and `prf3`: 0 diff pixels vs WARP on ARM64 and x64 (ARM64EC) `q2q_textest`, `PASS` on x86 (WOW64) `q2qgathertest_x86`, **-93.1 %** 5-tab Chrome settled escape rate (`250.1 -> 17.3 esc/s`), ~2 % SoC CPU (~49 °C GPU) with 5 live tabs open, and zero BSODs/TDRs/dumps. Skia Ganesh GPU rasterization via the `31.0.2.1` forwarder was re-tested on `v34` and kept off because it drops SVG/vector icons on FL 10_1.

## 2026-12-16

- Display / KMD (`h4r6e11`, `drivers/src/q2qa660`, `services/Q2qDpxDaily` `ev13`):
  - Decoupled `VidPnSourceId` from `VidPnTargetId` across `IsSupportedVidPn`, `EnumCofuncModality`, `CommitVidPn`, `SetVidPnSourceAddress`, `SetVidPnSourceVisibility`, `GetScanLine`, `ControlInterrupt`, `DescribeAllocation`, and vsync delivery. Windows 11 `Display.dll` (`SetDisplayConfig(0x8060 / 0x82a0)`) compacts active source IDs (`2 -> 1` or `2 -> 0`) when inactive paths are dropped, which previously caused external HDMI resolution and refresh-rate changes to fail across open+HDMI (`{1->0, 0->2}`), folded+HDMI (`{0->2, 1->1}`), and closed+HDMI (`{0->2}`) topologies.
  - Preserved 1:1 external primary scanout geometry matching `DMA0` (Windows 11 Settings `SDC_VIRTUAL_MODE_AWARE` virtual desktop scaling with Keep/Revert dialog and zero blackout, plus direct physical mode switches via `ChangeDisplaySettingsExW`), deduplicated CEA Short Video Descriptor VIC 63 `1080p120` when a `1920x1080` ~120 Hz DTD is already present, added nearest-Hz (`+-1 Hz`) commit fallback, and tracked `ModeIdx` in the DP link state so same-pixel-clock rate changes (`1080p60 <-> 1080p50`, `720p60 <-> 720p50`) retrain cleanly.
  - Verified on device across two boots (`hv19`, `hv20`): clean 1080p refresh-rate list (`119.98 | 99.97 | 60 | 50 Hz`, zero duplicate 120 Hz), compacted CCD (`0x8060`/`0x82a0`), physical GDI (`1280x720@60` / `1920x1080@119.98`), and Windows 11 Settings refresh/resolution switching verified across open+HDMI, folded+HDMI, and closed+HDMI postures with zero co-functional failures, zero TDRs/dumps, and fold/rotation unchanged.
- Fingerprint (`q2qfpadapter` `0.4.0`, `drivers/src/q2qfpadapter`):
  - Multi-chunk `TA_IDENTIFY_INIT` up to `4 * 0x96000` (`0x258000` bytes), matching the Android HAL (`libbauthserver.so`). Previously, two enrolled templates growing past `0x96000` bytes (614 400 B) after a template update were truncated in memory and caused instant `op 0` / biometric event 1005.
  - Added 12-byte Samsung template header validation on read and before persistence, atomic `.new` write with readback + `FlushFileBuffers` + `.prev` backup/recovery, and a `sawCapture` resting-finger guard.
  - Verified on device: both existing enrolled templates (`616 988 B` total) load intact across two chunks and `securefp` confirms both active slots (`1:2:`) reaching `op 4` (waiting for finger) with no re-enrollment required.

## 2026-12-15

- External display at 120 Hz (`h4r6e1..e8`, `q2qfold` `1.5.6`, `q2qbatt` `0.3.25`):
  - Direct DMA0 scanout adoption of external primaries, full EDID (block 0 + CEA extension) mode parsing up to 120 Hz, hardware-locked vsync pacing, fast present path without holding the engine lock, and external display thread priority boost. Confirmed fluid 120 fps output on a 1080p 120 Hz monitor over USB-C HDMI.
  - `q2qbatt` `0.3.25`: idle USB-C poll reduction ("lite" mode), USB-PD 9 V negotiation and powered hub hot-plug handling.
  - `q2qfold` `1.5.6`: updated external display policy and diagnostic controls (`ExtModeProbe=0` default).
- UEFI `rr4` (`uefi/drivers/Q2qRebootRecovery`):
  - Adds a `"Reboot to recovery (TWRP)"` entry to the Volume+ UEFI boot menu using the `misc` BCB (`boot-recovery`), and snapshots/restores consumed `\q2q\*.once` markers (`ipa-pil.once`, `spss-pil.once`) before rebooting so mobile data and Windows Hello remain ready on the next Windows boot. Confirmed on device.
- Cellular (`tools/cellular/mbbfilter/build_q2qmbbfilter_prov24c.py`):
  - Shutdown safety fix preventing a bugcheck when powering down after a modem RF failure.

## 2026-12-14 (morning)

- Idle interrupts traced to their drivers (`research/sustained-load.md`, `tools/analyze_q2q_isr.py`): the inner touch poll
  (~130/s) and the battery driver's USB-C poll (~114/s) were about half of the total with the lock screen on. Lighter
  versions of both are being tested; they bring those two vectors to ~85/s and are not adopted yet.

## 2026-12-14 (night)

- Sustained load measured with no desktop session (`research/sustained-load.md`). Under load the A78/X1 clusters throttle to
  as low as 30 % of their clock with the hottest CPU sensor at ~85 C; the GPU settles at ~70 % of its start rate under the
  miniport's thermal cap. No TDRs or crashes in the GPU and build runs.
- Android development: with a native ARM64 JDK in `%USERPROFILE%\.jdks` (Gradle finds it by itself), a full Android build
  takes 1 min 44 s instead of not finishing in 8 min on the x64 JDK Gradle would download. Excluding the build folders from
  Defender cuts another 20-25 %.
- `tools/q2q_anim_probe.cpp`: `canary` (per-cluster delivered clock) and `spin` (pinned busy threads) modes.

## 2026-12-13 (night)

- Fingerprint: service stop/restart no longer hangs. With the lock screen waiting for a finger, stopping or restarting the
  Windows Biometric service used to stay in "stop pending"; the adapter (0.3.9) now cancels the pending sensor capture when
  the service stops. Restart with the lock screen open: under 1 s. Enrolment and unlock are unchanged (confirmed by the user).
- `q2qese` 0.2.0: the secure element goes to D3 when no handle is open (on the daily image its supply stays on).

## 2026-12-13 (later)

- Fingerprint (Windows Hello) working. On the daily image, two fingers are enrolled from Settings, both unlock Windows and other
  fingers are rejected. Windows Hello needs an account with a PIN; no TPM is needed.
- WinBio adapter fixes, found with the adapter log on the phone:
  - a fresh Gatekeeper enrolment in every boot (the handle from an earlier boot no longer verifies);
  - captures the trusted app cannot use (finger still resting) no longer use up Windows Hello's enrolment captures;
  - identification passes every stored template, as Android does, so every enrolled finger matches;
  - no "could not scan" message before a touch.
- Clean install: the fingerprint step also turns fast startup off, so that TWRP can mount Windows read-write after a shutdown.

## 2026-12-13

- eSIM in the daily: the daily filter is now prov22d. With slot 2 empty, choosing "SIM 2" in Settings > Network & internet >
  Mobile network switches the modem to the eUICC, and Settings shows "Connect with eSIM" and the eSIM profiles page (add
  profile, profile list, EID, SM-DP address). Choosing "SIM 1" brings mobile data back, with no reboot or service restart.
  Checked on the phone from Settings itself, and on a normal daily boot (data from boot, sensors unchanged); Android sees no
  change afterwards. Known limits:
  - with a physical SIM in slot 2, "SIM 2" uses Qualcomm's own switch, not tested (no second SIM here);
  - mobile data on an enabled eSIM profile has not been tested under Windows yet;
  - the choice is not kept across reboots: Windows starts on SIM 1.
- eSIM: real slot switch working in trials (not in the daily filter yet). Choosing "SIM 2" in Settings with slot 2 empty moves the
  eUICC onto the second line with Android's power-down / switch / power-up sequence. Windows then reports "no eSIM profile" and
  probes the eUICC by itself; "SIM 1" brings mobile data back, with no service restart. Details in `research/cellular-sim.md`;
  builders in `tools/cellular/mbbfilter`.
- Daily UEFI dsp1 (865857e7) = pc2 plus the fingerprint secure path: `SSDT-Q2QSECA`, `SSDT-Q2QESE`, `Q2qL3cVoteDxe` and
  `Q2qSpssPilDxe`. Checked on the phone over four boots, two of them in a row with nothing installed:
  - mobile data, sensors and modem unchanged, no unexpected restarts;
  - the SPU starts and the encryption credential of the fingerprint app is restored at every boot.
  - WOA Helper 0.6.0 writes this image for "Quickboot to Windows".
- `q2qspss` is now a Plug and Play device (`Root\Q2qSpss`, `q2qspss.inf`). It starts at every boot and re-arms the SPU boot
  marker after the SPU reaches its NVM-ready state.
- The secure start-up (keymaster, then credentials 0/1/11) runs at boot as the scheduled task `\q2q\FpSecure`
  (`services/Q2qFpSecure`). Run inside the Windows Biometric service, the same code made that service fail; the WinBio adapter
  now only checks that the start-up has been done.
- Clean install: `install/fingerprint/Install-Q2qFingerprint.ps1` (first-boot step 5g) sets up the fingerprint stack. The
  trusted apps come from the user's own firmware.
- Windows lists the fingerprint reader and Settings shows the Windows Hello fingerprint entry. Like the PIN entry, it reports
  "This option is currently unavailable" on this phone, which has no TPM. Being investigated.
- Mobile data: choosing "SIM 2" in Settings with slot 2 empty, then "SIM 1" again, left the phone without mobile service until
  a reboot. The Qualcomm filter mapped the modem's line 1 to the empty slot and, on the way back, did not switch it back nor
  tell Windows. The daily filter (prov13g) now refuses that switch when slot 2 has no card: SIM 1 keeps working (checked on
  the phone with the switch made from netsh and from Settings, data answering before and after). With a card in slot 2 the
  switch works as before.
- eSIM, trial filter only: with the eUICC switched to the second SIM line, Settings > Network & internet > Mobile network
  shows "Connect with eSIM" and the eSIM profiles page (the existing profile is listed; add profile, EID and SM-DP address
  are shown). Windows talks to the eUICC over the MBIM UICC commands without errors. Selecting the eSIM from Settings
  without commands, and data on an eSIM profile, are next; the daily filter does not include this yet.

## 2026-12-12

- Fingerprint: the encryption credential the trusted app needs is now restored under Windows (tested on the phone without a
  finger; the sensor itself is not part of this step). This needed the K250A secure element, the SPU (Secure Processing
  Unit) and keymaster's StrongBox, all from Windows:
  - new drivers `drivers/src/q2qese` (secure element I2C) and `drivers/src/q2qspss` (SPU link, secure NVM, SPL listener),
    both GPL-2.0;
  - UEFI drivers `Q2qL3cVoteDxe` and `Q2qSpssPilDxe` and the table `SSDT-Q2QESE`, used only by trial images;
  - `q2q_fptest` gains `hvrestore` and `kminit`.
  - Details: `research/fingerprint.md`. Enrollment with a finger is the next test.

## 2026-12-09

- eSIM: the eUICC now answers under Windows. The daily UEFI is now pc2 (7215f0ef): pc1 plus only this change, checked on two
  boots with the eSIM switch and on a normal daily boot (mobile data on SIM 1, sensors and modem unchanged, no errors).
  WOA Helper 0.5.0 writes this image for "Quickboot to Windows".
  - It sits in the NXP NFC/eSE combo. Under Windows nothing powered it: its 1.8 V supply (L13C) was off and its enable line
    (GPIO 62) was held low.
  - A new UEFI driver (`uefi/drivers/Q2qL13cVoteDxe`) sets L13C to 1.8 V, enables it, waits 20 ms and raises the enable line,
    as Android does. With a 1 ms wait it did not work.
  - The modem then reports the eUICC, reads its EID and profile list, and Windows sees slot 2 as an eUICC.
  - Choosing the eSIM from Windows and managing profiles from Settings are the next steps.
  - Details and the tools (modem debug capture in Android and Windows, NFC power-cycle tool, TLMM probe) are in
    `research/cellular-sim.md` and `tools/cellular/`.
- Mobile data recovers on its own after a modem failure. The modem sometimes stops about 10 s after it starts (seen twice
  this week, with and without the eSIM enabled). Before, the data service then left every later boot without data until the
  UEFI marker was re-armed by hand from TWRP. Now the marker stays armed, and the next boot simply tries again (up to 3 failed
  boots in a row). Tested on the phone: a failed boot was followed by a boot with data.
  - Faster mobile data at boot: the data service no longer uses WMI, which is busy at startup. It reads the boot time,
    driver state and device state directly from the kernel, the service manager and the device manager. The modem now
    starts about 15 s earlier (21 s after the service starts instead of about 40 s). Checked on the PC against the WMI
    results (same answers for every device) and on the phone (modem OK, data up).
- WOA Helper 0.4.0: the "Quickboot to Windows" button writes the new daily UEFI (875f923f, which adds the Cortex-X1 core
  class).
- eSIM: Windows still does not see it.
  - The standard QMI slot switch (logical 2 to physical 3) has no effect under Windows, and later made the driver report the
    slot-1 SIM as missing, so it is not used.
  - Samsung's RIL switches with a sequence: power down SIM line 2, then the switch (UIM 0x46, logical 2 to physical 3), then
    power the line back up. Sent from the driver, the switch is now accepted, but the modem under Windows still does not show
    the eUICC, with or without an enabled profile. The extended switch (0x62) is rejected even with the port list the RIL adds.
  - The data service also finds the EFI partition without WMI now; the modem starts about 20 s after the service.
- Vulkan: the Geekbench 7 GPU benchmark now runs: score 1439, up from 350-362.
  - Turnip turned submits the q2q KMD refuses (more than 512 command buffers or 4096 buffers) into "device lost". It now
    splits them, in order, within those limits.
  - It also reports the KMD's real memory limits: 256 MiB per allocation and a 2 GiB heap.
  - The KMD now accepts single buffers of up to 768 MiB (was 256 MiB). Score 1488.
  - One workload (Feature Matching) binds a 547 MiB storage buffer. A660 buffer descriptors count at most 2^27
    elements, so it still fails validation. Turnip now clamps the count instead of wrapping it
    (`gpu/mesa/q2q-turnip-a660-buffer-count.patch`).
  - No regression in zink, DXVK or vkd3d-proton (same-boot A/B).
  - `gpu/mesa/q2q-turnip-kmd-limits.patch`.
- CPU: the firmware runs the A55, A78 and X1 clusters at or near their maximum clock. The 1498 MHz Windows shows is the
  boot value. Putting the X1 in its own MADT efficiency class makes Windows schedule single threads on it.
  - Geekbench 7 Single-Core +16-17 % in two cold pairs (980 vs 844, 987 vs 846); Multi-Core unchanged.
  - Not the default yet. Notes in `research/benchmarks.md`.

## 2026-12-08

- Mobile data now works with the physical SIM in either slot. The Qualcomm MBIM filter picks the subscription on its own,
  as Samsung's Android RIL does:
  - With a card in slot 1 it behaves exactly as the previous daily filter. This was checked by emulating both binaries
    with the same card states; the QMI requests are byte-identical.
  - With a SIM only in slot 2 it switches to the second subscription:
    - starts the secondary GW session on slot 2;
    - binds the driver's NAS and data-system (DSD) clients to subscription 2;
    - moves the default data subscription there with DSD `SWITCH_DDS`, as Android does when you pick the data SIM;
    - points its UIM requests at slot 2.
  - Tested on the phone in both positions:
    - SIM in slot 2: registered on the home network (5G SA), packet service attached, APN context and IPv4 up.
    - SIM moved to slot 1: the filter took the original path, and data came up the same way.
    - Both times an HTTP check over the modem passed for the whole session.
  - The NAS dual-standby request for the data subscription is not supported by this modem (error 94). The DSD message
    is the one that works.
  - Notes in `research/cellular-sim.md`. Not yet done: Windows' own SIM selection and the eSIM.
- Geekbench 7 reported "No compatible GPUs found". Its Vulkan device list keeps a GPU only with 8-bit storage and
  int8 (`storageBuffer8BitAccess`, `shaderInt8`) plus the 16-bit pair, and turnip had no 8-bit storage on a6xx.
  - `gpu/mesa/q2q-turnip-a6xx-8bit.patch` adds both. 8-bit access to storage buffers and shared memory is emulated with
    32-bit loads and atomic stores. Global memory stays native. 8-bit ALU runs at 16 bits.
  - Checked on the phone: Geekbench's filter passes, an 8-bit compute test gives 0 wrong values, and OpenGL (zink),
    DXVK D3D11 and vkd3d-proton D3D12 show no regression.
  - A first version also emulated global memory and broke vkd3d-proton's GDeflate shader. That case is fixed.
  - The Geekbench GPU run itself is still pending: the free version needs Internet.
  - CPU: core placement and per-core speed tool; putting the Cortex-X1 in its own MADT efficiency class works but gave
    no gain in the measured load.
  - Notes in `research/benchmarks.md`, tools in `tools/benchmark`.
- Fingerprint: the app now accepts the Gatekeeper auth token (`hat_op` status 0, tested without a finger). Three fixes:
  - the token goes at request +4;
  - its challenge must come from the app's pre-enroll control command and is read big-endian;
  - a v3 patch of the Qualcomm TrEE driver (`tools/fingerprint/build_q2qtree_mdtlen.py`) hands the caller's response
    buffer to the app, as on Android.
  The WinBio adapter does the same session before enrolling. Enrollment and Windows Hello with a finger are not tested yet.
- Fingerprint, correction: TrustZone randomness was never broken. Each `securefp` command demands exact request and
  response lengths and answers 0x33 otherwise. `generate_challenge` needs 0x40/0x80 and `hat_op` needs 0x480/0x440; we
  were sending other sizes. With the right sizes the app returns a fresh random challenge under both Android and Windows.
  The Gatekeeper encoder also wrote 64-bit challenges as zero-length integers; that is fixed too. The auth token now
  reaches the app, which rejects its MAC: the key `skeymast` exports to `securefp` is not the one it signs tokens with
  (the Keymaster shared-HMAC setup is the next lead). New Android reference probe `tools/fingerprint/q2q_qseeprobe.c`.
  Details in `research/fingerprint.md`.
- Second SIM slot and eSIM: the phone's eSIM shares the second SIM line (Samsung "TSDS"), and the Qualcomm MBIM driver only
  handles the first subscription and slot 1. Starting the SIM in slot 2 as primary, and Windows' own SIM selection, were both
  accepted by the modem but never made the SIM ready. Mobile data in Windows needs the SIM in slot 1 for now. Notes in
  `research/cellular-sim.md`, Android probes in `tools/cellular`.
- Fingerprint: the session key chain and a Gatekeeper hardware auth token now work from Windows (`q2qfp_key.c`,
  `q2qfp_gk.c`), and an enrollment with the finger reaches 100 %. The app still cannot hand out the template: its
  random-number call to TrustZone fails under Windows for this 64-bit app (a 32-bit app gets random bytes fine). Clock and
  bus votes for the key manager and crypto engine were tried and ruled out. Details in `research/fingerprint.md`.

## 2026-12-07

- Fingerprint: Samsung's trusted app `securefp` now loads from Windows and talks to the sensor, and Windows lists the reader
  as a WinBio unit. Three fixes were needed:
  - ACPI: the Qualcomm TrEE driver exposes file-loaded trusted apps only after `qcsecapp` (ACPI `QCOM1AE4`) provides the
    "TZ apps" OS service. New table `uefi/acpi/ssdt/SSDT-Q2QSECA.asl`.
  - Loading: Samsung's TrustZone refuses the TrEE driver's way of loading an app (whole image, metadata length 0) with
    `EINVAL`. `tools/fingerprint/build_q2qtree_mdtlen.py` patches the driver to pass the metadata length as Linux does, and
    `tools/fingerprint/q2q_mdt_linux.py` lays out the app image like Linux (`.mdt` followed by the segments).
  - WinBio adapter: linked with `/INTEGRITYCHECK`, and "no calibration" answered with `E_NOTIMPL`.
  - The sensor check now returns 6 with the sensor powered (0 without). Enroll and identify calls wait for the finger.
  - Enrolling a finger in Windows Hello is the next test.
  - `tools/fingerprint/q2q_wpp_map.py` and `q2q_wpp_dump.py` read the driver's WPP trace without format files.

- Fingerprint (work in progress): the sensor's SPI pads are protected by TrustZone; reading them from Windows crashes it, so
  the sensor can only be used through Samsung's trusted app. A WinBio stack on top of that app is written:
  - `drivers/src/q2qfp`: WBDI driver for power, reset and interrupt;
  - `drivers/src/q2qfpadapter`: sensor and engine adapters, plus a TrEE client to load and call the app.
  It is not tested on the phone yet. Notes in `research/fingerprint.md`, tools in `tools/fingerprint`.
- Chromium apps (Chrome, Edge, Steam, Discord) raster pages on the CPU: Chromium allows GPU rasterization on Qualcomm GPUs
  only from driver version 31.0.2.0, and DXGI reports 0.0.0.0 because the user-mode driver forwarder has no version
  resource. With `gpu/mesa/q2qa660umd-version.rc` linked in, GPU rasterization turns on and is stable, but in a repeated
  A/B on the phone (auto-scrolling heavy page with Chrome, Discord and Steam open) it was not faster and used more CPU in
  Chrome, so the installed forwarder stays without it.
- Microphone works: own PortCls WaveRT driver `drivers/src/q2qmic` on top of the APR client gives Windows a normal capture
  endpoint (Voice Recorder and messaging apps record from it). Real sound verified. A click every 20 ms (the audio engine read
  ahead of the reported position) is fixed with a smooth position; gain raised (codec +24 dB plus a registry software gain).
  Boot-time setup `tools/adsp/q2qmicup.ps1` (scheduled task) arms the ADSP with the microphone supply vote. Speakers not yet.
- Microphone (trials only): the microphones answer under Windows. Their 1.8 V supply, pm8350c L12, is always-on in Android
  and off under Windows; a PMIC vote for it in the ADSP's PEP resource file fixes the all-zero samples. Android probe in
  `tools/adsp/android`, notes in `research/audio.md`. No endpoint yet.
- S Pen works on the inner display: with a real pen the coordinates were rotated 90 degrees; the default axis mapping of
  `drivers/src/q2qspen` is now InvertX 1, InvertY 1, Swap 0.
- Microphone (trials only): the capture stall was a limit of the probe, not of the DSP. The whole digital path to Windows
  memory works and the DMIC clock reaches the pad, but no microphone answers yet (supply still to find). `q2qapr` gains an
  I2C step for the s2mpb02 PMICs. Notes in `research/audio.md`.

## 2026-12-06

- Microphone: own APR client for the audio DSP (`drivers/src/q2qapr`, trials only). From Windows it opens the DSP's APR
  channel through the BSP GLINK driver, votes the LPASS codec power, sets the codec clocks, programs the digital-mic path,
  starts the codec DMA port and runs an ASM capture session that writes 20 ms PCM buffers into Windows memory. The samples are
  still zero and there is no endpoint yet. Notes in `research/audio.md`; tools in `tools/adsp`.
- S Pen: the Wacom digitizer of the inner panel answers under Windows. Its 3.3 V supply (LDO11 of the main s2mpb02 sub-PMIC)
  is off under Windows; with it on, the chip answers on its own pads driven as GPIOs (no GENI serial engine) and returns a
  valid query (14979 x 11994, 4095 pressure levels). New driver `drivers/src/q2qspen` (GPL-2.0, root-enumerated HID pen,
  polled IRQ) installs and starts on the phone; drawing with a pen is not tested yet. Notes in `research/spen.md`.
- Audio: the BSP audio manager (ADCM) now starts with the calibration-extension values set at run time, but its trace shows
  why no endpoint will follow: the Windows audio drivers speak AudioReach (GPR/SPF) and the ADSP firmware that TrustZone
  accepts on this phone is the older Elite/APR stack. The BSP route to the microphone is closed; see `research/audio.md`.
- Audio (microphone front, trials only): the audio DSP now starts under Windows. A trial SSDT
  (`uefi/acpi/ssdt/SSDT-Q2QADSP.asl`) declares the ADSP node and `tools/adsp/adsp-arm.ps1` arms it with the phone's own
  signed ADSP image; TrustZone authenticates it, the subsystem stays up and charging is not affected. The audio manager
  (ADCM) is enumerated but does not start yet. The Fold3 has no WCD938x codec in use: its microphones are LPASS digital
  mics. Notes in `research/audio.md`.
- q2qbatt 0.3.21: the battery temperature read no longer keeps the PMIC SPMI device open (qcspmi accepts one open), which
  since 0.3.20 kept DpxDaily from checking the USB-C video rails, so external video was off. DpxDaily now waits for
  registry change notifications instead of polling every 1-2 s.
- q2qfold 1.5.0: folded, the cover rotation reads the accelerometer by sensor events instead of polling it every
  second. Each poll cost the sensor host ~50-100 ms of CPU; folded idle drops from ~12-14 % of a core to the level
  with no accelerometer at all (~1 %), and a turn is seen after ~0.6 s instead of ~1.4 s. `AccEvents = 0` restores polling.
- WOA Helper q2q 0.3.0: the Android -> Windows button writes the current everyday UEFI (thermal zones, USB-C video rail).
- Temperatures. The UEFI gets an SSDT (`uefi/acpi/ssdt/SSDT-Q2QTZ.asl`) with nine read-only ACPI thermal zones
  whose `_TMP` reads the SoC's TSENS sensors (hottest valid sensor of each group: little and big CPU cores, GPU,
  NPU, memory, modem, cameras, video, always-on). Windows lists them as ACPI thermal zones; the temperatures
  follow the load (idle ~50-60 °C, CPU 85 °C with all cores busy). No trip points, so Windows never throttles
  on them. q2qbatt 0.3.20 reports the battery temperature, read from the battery thermistor through the PMIC
  ADC like Android does. Task Manager shows a GPU temperature field, but only fills it from a WDDM 2.4 driver.
- q2qbatt 0.3.19: the USB-C role no longer rewrites its ~100 diagnostic registry values every 500 ms, only
  when one changes.
- Fixed the 2-10 s freezes under load. The D3D10/11 driver never gave the kernel resource of a destroyed
  shared or opened surface back to the runtime (`pfnDeallocateCb`), so it was only freed when the device
  was destroyed: DWM kept every Chromium window surface it had opened and grew by ~20 MB per minimize /
  maximize until it ran out of GPU memory. Now DWM stays at ~250-390 MB under load, also with Discord
  and Steam (the same fix in the ARM64EC and x86 builds). Mesa patch updated; `tools/q2q_share_probe.cpp`
  reproduces the problem without DWM.
- `tools/q2q_anim_probe.cpp`: measures window animations and DWM frame timing (1 ms sampling) and logs
  per-second system counters (CPU per core, memory, paging, GPU memory per process). With it, the
  2-10 s freezes under load were traced to DWM running out of GPU memory (known issue in the status page).
- Cover auto-brightness from the cover's own light sensor. The sensor hub has two light sensors (TCS3407 on
  the inner side, STK3A9X next to the cover), but Qualcomm's `qcSensors.dll` keeps one sensor per type and
  dropped the second. `drivers/tools/make_qcsensors_q2q.py` rebuilds the q2q `qcSensors.dll` from the BSP
  binary (the earlier light / proximity fixes plus a small routine that registers the cover sensor as a
  second Windows light sensor); `Fetch-Dependencies.ps1` generates it and `Install-Drivers.ps1` installs it
  once signed. q2qfold 1.4.0: folded with "change brightness automatically" on, the cover level follows the
  cover sensor (qcSensors' own light response curve, the one Windows uses on the inner display, shifted by
  the slider; smoothed, brightening in about 1.5 s and dimming in about 4 s); off, the slider level as
  before. Open, Windows keeps the inner sensor as its default light sensor (q2qfold keeps it primary).
- Cover display when folded: the switch to the cover takes about 0.3 s instead of 2-6 s, and the
  Windows brightness slider and rotation lock work. The GPU / display driver (`h4r6cv2`) reads the fold
  sensor every 128 ms, publishes the fold state for q2qfold and keeps the inner panel connected (dark)
  while folded (`Q2qFoldKeep`, set by the INF). q2qfold 1.3.0 switches to the cover as soon as the
  driver reports the fold (q2qfold 1.3.1). Folded, q2qfold sets the cover brightness from the slider
  level; Windows auto-brightness, which reads the inner panel's light sensor, does not dim the cover.
  DpxDaily accepts the new driver.
- q2qbatt 0.3.18: the battery charge current is set to 1800 mA while charging (Windows inherited
  100 or 900 mA from the previous boot, so the battery could not take more even with a good charger).
  The input limit is unchanged.

## 2026-12-05

- UEFI source published as the `q2q` branch of the Mu-Silicium fork (agcarbajo/Mu-Silicium); the
  patch is gone. `uefi/build.py` builds that branch and composes the image in daily use (SSDTs, PEP
  list edit, IPA firmware loader) with `uefi/tools/q2q_image.py`.
- `acpi/DSDT.asl` now holds the GPU devices of the daily DSDT; added the `Q2QGPU64` and `Q2QTREE` SSDTs.
- The daily UEFI image is attached to the `uefi-2026-12` release.

## 2026-12-04

- External display with a powered USB-C hub; folded with the case closed, only the external screen
  stays on (q2qbatt 0.3.17, q2qfold 1.2.4). DpxDaily logs USB-C changes.
- GPU / display driver sources updated to the build in use (`h4r6it2`): GPU frequency boost on
  animations and a slow display tick while idle.
- Mesa patch updated: submit merging in DWM, render target restore fix for ghost icons, geometry
  shaders in `tgsi_to_nir` (WebGL in Edge); the `umd.env` defaults are documented.
- q2qbatt 0.3.14: charge input limit raised to 1500 mA when the source offers it; charges from the
  PC cable and from a powered USB-C hub.
- q2qfold 1.2.4: folding with an external screen keeps the cover and external screens on; less CPU
  while folded.
- Q2qDpxDaily accepts the current GPU driver; new Q2qDwmPin service (DWM composition thread on the
  X1 core).
- Status: charging partial, external display while folded working.

## 2026-12-03

- Published the sources: GPU / display kernel driver (`drivers/src/q2qa660`, Qualcomm firmware
  generated locally with `tools/gen_kmd_firmware.py`), Mesa patch (`gpu/mesa`), touch driver for
  both panels, battery and USB-C driver with DisplayPort alt mode, fold agent, data and sensor
  services, USB-C display service, clean install scripts, dual boot app and the SSDTs of the
  current UEFI image.
- Status updated: external display over USB-C (DisplayPort alt mode), cover touch, fold detection,
  auto-rotation, inner auto-brightness, proximity, mobile data, USB host, Bluetooth and battery
  working; charging and GPS not working.
- The status table now lists hardware only; graphics API details moved to the GPU guide.
- Fixed outdated notes: the cover panel works at 60 Hz, and 32-bit x86 games run on the GPU.

## 2026-11-17

- Status: Adreno 660 acceleration with our own WDDM driver and Mesa (DWM / transparency, browsers,
  D3D9–12, Vulkan, OpenGL, ARM64 and x64), 120 Hz and brightness on both panels, independent
  displays, Bluetooth radio and battery reporting — all on the development unit; the GPU package
  is not released yet.
- New guides: GPU driver and games, updating the UEFI, returning to TWRP.
- New research notes: GPU / display bring-up and the automatic return to TWRP.
- Added the battery driver source (`drivers/src/q2qbatt`) and the Bluetooth / battery SSDTs
  (`uefi/acpi/ssdt`).
- The LMH-fixed PEP is no longer redistributed: `Fetch-Dependencies.ps1` generates it from the BSP
  and it is signed locally.
- Removed `STATE.md` and the October GPU research snapshot (superseded).

## 2026-10-20

- First public snapshot: q2q UEFI (Mu-Silicium patch, DSDT, buttons), main touch driver and
  package, PEP LMH fix, pinned dependency fetcher and offline driver installer.
- Main touch, Wi-Fi and power / volume buttons working; 200% scaling by default.
