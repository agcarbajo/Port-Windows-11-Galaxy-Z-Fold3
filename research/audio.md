# Audio (microphone front)

Status 2026-12-06 (night): the audio DSP (ADSP, Qualcomm LPASS Q6) runs under Windows. The BSP audio stack cannot talk to it
(see "Stack mismatch"), so we talk to it ourselves over APR (see "Own APR client"). A capture session already delivers PCM
buffers into Windows memory. Since 2026-12-07 the microphone works as a normal Windows capture endpoint (see the end).

## What works

- `uefi/acpi/ssdt/SSDT-Q2QADSP.asl` declares `\_SB.ADSP` (`QCOM1A1B`). Its interrupt is GSIV `0x206` (PDC pin 6 of the phone's
  device tree) and its `_DEP` list matches the Lahaina reference. It has no `_SUB`, so the BSP subsystem driver binds the node
  but loads nothing by itself. Revision 2 adds the `ADCM` child (`_ADR 1`) of the reference. The SSDT is for trials only and is
  not part of the everyday build.
- PIL `SubsystemLoad\ADSP` = `0x85200000` / `0x3000000`, the device-tree region (the MTP value `0x86100000` / `0x2100000`
  does not fit the phone's ADSP image).
- `tools/adsp/adsp-arm.ps1` arms the node at run time with volatile keys: the ADSP values of the BSP extension, the phone's own
  signed ADSP image (squashed from the Samsung firmware, not distributed here) and the extension's `RADS.bin` power votes.
  Result: TrustZone authenticates and starts the ADSP (`pas_auth_reset` 0), `\Device\SUBSYS_ADSP` stays up, and charging and the
  other subsystems are not affected.
- With the BSP child list, the subsystem driver enumerates the ADCM (audio DSP and calibration manager) device and the BSP driver
  binds it. Without the values of the BSP calibration extension (which only matches `...&SUBSYS_MTP08350`) ADCM fails in
  AddDevice (no `AudioCalibSettings` key). With `ADCMPowerResource` and `AudioCalibSettings` set (volatile, at run time) ADCM
  reaches problem 0 and enumerates the AUCD child.

## Findings

- The Fold3 does not use the WCD938x codec or the WSA883x amplifiers (both disabled in the device tree). The microphones are
  digital mics wired to the LPASS (VA/TX macro DMIC pins), and the speakers use two Cirrus CS35L41 amplifiers over TDM. The
  MTP audio topology of the BSP does not describe this hardware.
- The Samsung ADSP firmware has an `audio_pd` but no `charger_pd`. Listing `charger_pd` in the subsystem's PD list makes the
  driver wait for it and stop the ADSP after ~55 s.

## Stack mismatch (why the microphone will not work through the BSP drivers)

- `qcadcm8350.sys` logs through WPP with the text already formatted, so a plain ETW session with its control GUID
  `{1c2b2962-2c8a-4bd0-9e6a-022be277c9e4}` is readable without TMF files (`tools/adsp/decode_qcadcm_etl.py`).
- With ADCM started, its trace shows: GLINK edge `lpass` up, then opening the `adsp_apps` channel fails, `gpr` init fails for
  the ADSP domain and the D0 entry ends with "IO status NOT READY". AUCD stays at problem 31.
- The BSP ADCM is an AudioReach client (GPR packets, SPF graphs, channel `adsp_apps`). The Samsung ADSP firmware, and also the
  ADSP image shipped in the 8350 BSP, is the older Elite stack (APR, channel `apr_audio_svc`, `qurt_elite`, AFE): no
  `adsp_apps`, no SPF. Android on this phone uses `qcom,msm-audio-apr`.
- Ways left, both large: our own APR client (what Linux's `q6core`/`q6afe`/`q6asm` do) with a capture miniport, or capture from
  the LPASS VA macro and its DMA without the ADSP.

## Own APR client (trials, `drivers/src/q2qapr`)

- Transport: the BSP GLINK driver exports the Qualcomm glink API to other drivers (`IRP_MN_QUERY_INTERFACE`, details in the
  driver README). Opening `apr_audio_svc` on the `lpass` edge works from a plain WDM driver; the ADSP answers with 32-byte APR
  headers.
- Verified on the phone, step by step: AVCS reports the DSP ready; AFE accepts the LPASS hardware votes (macro and digital
  codec blocks) and sets the codec clocks (TX core/NPL 0x30C/0x30D, VA core/NPL 0x30B/0x310, 19.2 MHz); the VA and TX macro
  registers can then be read and written from Windows; AFE configures and starts the codec DMA port `TX_CDC_DMA_TX_3`
  (0xB037); a Windows buffer mapped with `SHARED_MEM_MAP_REGIONS` (physical address with the 0x1801 stream bits, as Android's
  audio ION) is written by the DSP; an ASM capture session through an ADM COPP (NULL topology) runs and returns 20 ms buffers.
- Main microphone path (from the phone's `mixer_paths.xml`): TX decimator 0 <- DMIC1, `TX_DEC0 Volume` 102 (+18 dB), AFE port
  `TX_CDC_DMA_TX_3`. The DMIC clock is generated in the VA macro (`DMIC0_CTL`, 2.4 MHz) and the DMIC pads are LPASS LPI GPIO 6
  (clock) and 7 (data), function 1.
- The "stall after 49 reads" was the probe itself: its reply table held 64 packets. With a larger table the capture runs for
  as long as asked and the DSP answers every command.
- The digital path works: switching the pull of the DMIC data pad (LPI GPIO 7) during a capture gives full-scale steps in the
  PCM, so the PDM input, decimator, codec DMA, ADM, ASM and the Windows buffer all work. The DMIC clock reaches the pad (the
  APPS TLMM input of GPIO 174, the same pad as LPI GPIO 6, toggles while the VA clock is on and stops when it is off). The codec
  is bolero 2.0.
- Microphone supply found (2026-12-07). In Android (root, an `AudioRecord` probe that keeps the samples in memory,
  `tools/adsp/android`) the microphones give real level and no regulator changes state while recording, so they hang off an
  always-on rail. Of the rails Android keeps on without any consumer, **pm8350c L12 (1.8 V, RPMh `ldoc12`) is off under
  Windows**. Adding `PMICVREGVOTE {"PPP_RESOURCE_ID_LDO12_C", 1, 1800000, 1, 7, 0}` to every PSTATE of the ADSP's PEP
  resource file turns it on when the ADSP starts, and then DMIC1, DMIC3 and DMIC5 deliver data (stable noise floor per
  microphone instead of all-zero samples). pm8350c L9 and the s2mpb02 buck-boosts are not needed.
- Real sound verified (2026-12-07): with a person speaking and clapping near the phone, DMIC1 goes from rms ~7 (silence) to
  rms 100-260 in bursts that follow the sound; DMIC3 and DMIC5 also follow it.

## Capture endpoint (`drivers/src/q2qmic`)

- PortCls WaveRT miniport on top of the APR client: Windows shows "Microphone (Galaxy Z Fold3 microphone (q2q))", WASAPI and
  normal apps (Voice Recorder, a messaging app) record from it. A 12-minute recording ran without errors.
- The first version clicked every 20 ms: the audio engine read up to one 20 ms frame past the reported position and got stale
  ring data. Reporting a smooth 48 kHz position 30 ms behind the written data fixed it (the WASAPI capture is now bit-identical
  to the frames the driver receives).
- Level: at the same codec gain our silence and sound levels match Android's AudioRecord levels; Windows apps apply no AGC,
  so the driver adds gain (TX DEC0 +24 dB, plus a software gain in the registry, `SoftwareGainDb`, default 18 dB).
- Persistent setup: scheduled task `q2q\MicUp` (`tools/adsp/q2qmicup.ps1`) arms the ADSP at boot with the L12 vote and then
  enables the device. It needs the UEFI with SSDT Q2QADSP and the PIL values above.
- Open: speakers (CS35L41 over TDM), a fuller noise check against Android, the BSP ADCM child still shows as failed.
