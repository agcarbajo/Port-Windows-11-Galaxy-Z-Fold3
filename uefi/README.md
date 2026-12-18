# UEFI

Galaxy Z Fold3 (`q2q`, SM-F926B) UEFI. The source is the
[`q2q` branch of agcarbajo/Mu-Silicium](https://github.com/agcarbajo/Mu-Silicium/tree/q2q), a fork of
[Project-Silicium/Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium) at commit
`aed54edbb704c62493a1a27bbbc00aa51e5bd179`. The image boots from the phone's `boot` partition (Android boot
image header v3); `recovery` keeps TWRP.

An earlier image is published in [Releases](https://github.com/agcarbajo/Port-Windows-11-Galaxy-Z-Fold3/releases/tag/uefi-2026-12); the daily image (below) is newer.
To flash it, see [Updating the UEFI](../guides/English/update-uefi-en.md).

## Contents

| Path | Description |
| --- | --- |
| `build.py` | Clones the fork at the pinned commit, builds it and composes the daily image |
| `tools/q2q_image.py` | Adds the SSDTs, the IPA firmware entry and `Q2qIpaPilDxe` to a built image (used by `build.py`) |
| `acpi/DSDT.asl` | q2q DSDT (UFS, CPUs, GPIO, PEP, SMMU, GPU, touch SPI, PCIe/Wi-Fi) |
| `acpi/buttons.asl` | Power / volume buttons (SPMI, PMIC, PMIC GPIO and Generic Buttons device), included by `DSDT.asl` |
| `acpi/ssdt/` | SSDTs of the daily image (see below) |

Changes in the `q2q` branch:

- `q2qPkg`: Android boot image header v3 (required by the Fold3 bootloader); FVMAIN fixed at 0x640 blocks so
  the extra tables fit.
- `PlatformBootManager.c`: board bring-up before Windows starts: touch panel power (S2DOS05), PCIe0/Wi-Fi
  (clocks, GDSC, PHY, link), dynamic MCFG/IORT and the SMMU stream mapping of the Wi-Fi endpoint, cover panel
  rows of the boot splash set to black. Read-only diagnostics are published as volatile UEFI variables.
- `AcpiTableUpdate.c`: ChipInfo output fix (32-bit outputs written into 32-bit variables).
- `MassStorage.c`: exposes UFS LU0–LU7 in Mass Storage mode.
- `MemoryInitPei.c`, `Sec.c`, `ArmSmmuDetachLib`: DXE page-table splits never turn the MMU off (SEC copy of the
  live translation-entry helper); the SMMU detach result is kept in HOBs.
- `q2qPkg/Drivers`: `Q2qIpaPilDxe` (IPA clock vote, one-shot IPA firmware load for mobile data),
  `Q2qIpaVoteDxe` (its predecessor) and `Q2qCoverTouchPowerDxe` (not in the image: the inner touch panel fails
  with it).

## Building

Linux or WSL, with Python 3.11+, `iasl` (`acpica-tools`) and Mu-Silicium's dependencies (`setup_env.sh -p apt`
on Debian/Ubuntu: clang, lld, llvm, nasm, mono, gcc-aarch64-linux-gnu, uuid-dev, python3-venv):

```bash
python3 uefi/build.py                     # work directory ~/Mu-Silicium-q2q
python3 uefi/build.py --workdir ~/mu-q2q  # must not contain spaces
```

The first run downloads ~6 GB of sources. Output in `uefi/out/`:

- `q2q-uefi-RELEASE.img`: boot image.
- `q2q-uefi-RELEASE-boot-partition.img`: the same image padded to the exact size of the `boot` partition
  (100663296 bytes).

Only RELEASE is built: a DEBUG build leaves no room in FVMAIN for the extra tables.

## How the image is composed

1. `acpi/DSDT.asl` is compiled into Silicium-ACPI's q2q folder, and the Lahaina MADT (`APIC.aml`) is patched:
   GIC MSI frame reduced to SPI base `0x320` / count `0x40`, matching the PCIe MSI windows of the device tree.
2. `build_uefi.py -d q2q -r RELEASE` builds the image; `q2qPkg/Q2qIpaPil.dsc` builds `Q2qIpaPilDxe`.
3. `tools/q2q_image.py` changes only FVMAIN:
   - appends the SSDTs below to the AcpiTables file, in this order;
   - edits one name in the DSDT: `\_SB.PEP0.STND` returns `DMQL` instead of `DMPB`, so the PEP loads the device
     list of `Q2QL1W` (`\_SB.PEP0.LQMD`) instead of the DSDT's;
   - adds IPA (PAS 15, `\image\ipa_fws` on the ESP) to `uefipil.cfg`, in place;
   - appends `Q2qIpaPilDxe`.

| SSDT | Purpose |
| --- | --- |
| `Q2QGPU64` | 64-bit GPU addressing for the GPU driver |
| `Q2QTREE` | TrEE device (TrustZone access) |
| `Q2QBTUR` | Bluetooth UART and QCA6490 |
| `Q2QBATD` | I2C controllers and device for [`q2qbatt`](../drivers/src/q2qbatt) |
| `Q2QUSBH` | USB host (xHCI) |
| `Q2QVBUS` | USB VBUS / USB-C role of `q2qbatt` |
| `Q2QCTBB` | Cover touch controller |
| `Q2QGLNK`, `Q2QSSDD` | Sensor DSP (SLPI): GLINK, PIL |
| `Q2QPDSR`, `Q2QMRFS`, `Q2QAMSS`, `Q2QMDSM`, `Q2QMDEP` | Modem |
| `Q2QIPA`, `Q2QPIPA` | IPA (mobile data) and its PEP entry |
| `Q2QARPC`, `Q2QSCSN`, `Q2QSEN2` | Sensor DSP: FastRPC, sensor devices |
| `Q2QL1W` | PEP device list (UFS0, IPA, USB0); USB0 votes LDO1_B for the USB-C DisplayPort PHY |
| `Q2QTZ` | Thermal zones (read only): CPU little / big cores, GPU, NPU, memory, modem, cameras, video and always-on block, from the TSENS sensors; no trip points |

Since 2026-12-13 the daily image (dsp1, 865857e7) also has `SSDT-Q2QSECA` (TrEE secure-app service), `SSDT-Q2QESE` (K250A
secure element on `\_SB.I2C9`), `drivers/Q2qL3cVoteDxe` (1.8 V for the secure element) and `drivers/Q2qSpssPilDxe` (boots the
SPU when `\q2q\spss-pil.once` is on the ESP and reserves its GLINK edge for `drivers/src/q2qspss`, which re-arms the marker).

`build.py` reproduces the image of the release: every module is identical except `SmBiosTableDxe`, which
carries the build date. `Q2QTZ` (2026-12-06) is newer than the published release image.

Bluetooth also needs a PEP with corrected clock data for the UART (`gcc_qupv3_wrap2_s4_clk`): with the BSP PEP,
opening the UART bug-checks (0x14E).

Since 2026-12-15 the daily image (`rr4`, `3d34f21b`) also includes `drivers/Q2qRebootRecovery` (`Q2qRebootRecoveryDxe` and `Q2qRebootRecoveryApp`), which registers a `Reboot to recovery (TWRP)` entry in the firmware boot menu (via the `misc` BCB) and restores any `\q2q\*.once` markers consumed during `ReadyToBoot` before resetting into recovery.

Since 2026-12-18 the daily image (`cam3`, `4918dd5b`) builds on `rr4` by adding `SSDT-Q2QCAMP` (`CAMP` `QCOM1A32`, SM8350 DT resources) and `SSDT-Q2QCAM3` (`MPCS` 6-CSIPHY, `JPGE`, `VFE0` with 23 SM8350 IRQs, and all 5 Fold3 camera sensor nodes including the inner under-display camera `CAMI`).
