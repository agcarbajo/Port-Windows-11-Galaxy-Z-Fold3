# Audio (microphone front)

Status 2026-12-06: the audio DSP (ADSP, Qualcomm LPASS Q6) runs under Windows. There is no audio endpoint yet.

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
  binds it. ADCM does not start yet (problem 31, `STATUS_UNSUCCESSFUL`), also with `audio_pd` as the only PD.

## Findings

- The Fold3 does not use the WCD938x codec or the WSA883x amplifiers (both disabled in the device tree). The microphones are
  digital mics wired to the LPASS (VA/TX macro DMIC pins), and the speakers use two Cirrus CS35L41 amplifiers over TDM. The
  MTP audio topology of the BSP does not describe this hardware.
- The Samsung ADSP firmware has an `audio_pd` but no `charger_pd`. Listing `charger_pd` in the subsystem's PD list makes the
  driver wait for it and stop the ADSP after ~55 s.
