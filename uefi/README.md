# UEFI

Galaxy Z Fold3 (`q2q`, SM-F926B) UEFI, built from
[Project-Silicium/Mu-Silicium](https://github.com/Project-Silicium/Mu-Silicium) at commit
`aed54edbb704c62493a1a27bbbc00aa51e5bd179`. The image boots from the phone's `boot`
partition (Android boot image header v3); `recovery` keeps TWRP.

## Contents

| Path | Description |
| --- | --- |
| `build.py` | Clones Mu-Silicium at the pinned commit, applies the q2q changes and builds the image |
| `patches/mu-silicium-q2q.patch` | q2q changes to Mu-Silicium (see below) |
| `acpi/DSDT.asl` | q2q DSDT (UFS, CPUs, GPIO, PEP, SMMU, touch SPI, PCIe/Wi-Fi) |
| `acpi/buttons.asl` | Power / volume buttons (SPMI, PMIC, PMIC GPIO and Generic Buttons device), included by `DSDT.asl` |
| `acpi/ssdt/SSDT-Q2QBTUR.asl` | Bluetooth UART and QCA6490 device (see below) |
| `acpi/ssdt/SSDT-Q2QBATD.asl` | Battery I2C controllers and the device for [`q2qbatt`](../drivers/src/q2qbatt) (see below) |

The patch contains:

- `Resources/Configs/q2q.toml`: Android boot image header v3 (required by the Fold3 bootloader).
- `PlatformBootManager.c`: board bring-up done before Windows starts — touch panel power
  (S2DOS05), PCIe0/Wi-Fi bring-up (clocks, GDSC, PHY, link), dynamic MCFG/IORT and the SMMU
  stream mapping for the Wi-Fi endpoint. It also publishes some read-only diagnostics as
  volatile UEFI variables.
- `AcpiTableUpdate.c`: ChipInfo output fix (32-bit outputs written into 32-bit variables).
- `MemoryInitPei.c`: publishes the SEC copy of the live translation-entry helper so that DXE
  page-table splits never turn the MMU off.
- `MassStorage.c`: exposes UFS LU0–LU7 in Mass Storage mode.

`build.py` also patches the Lahaina MADT (`APIC.aml`): the GIC MSI frame is reduced to SPI
base `0x320` / count `0x40`, matching the PCIe MSI windows of the device tree.

## Building

Linux or WSL, with Python 3.11+, `iasl` (`acpica-tools`) and Mu-Silicium's dependencies
(`setup_env.sh -p apt` on Debian/Ubuntu: clang, lld, llvm, nasm, mono, gcc-aarch64-linux-gnu,
uuid-dev, python3-venv):

```bash
python3 uefi/build.py                     # DEBUG (default, tested)
python3 uefi/build.py --target RELEASE
python3 uefi/build.py --workdir ~/mu-q2q  # work directory must not contain spaces
```

The first run downloads ~5 GB of sources. Output in `uefi/out/`:

- `q2q-uefi-<TARGET>.img`: boot image.
- `q2q-uefi-<TARGET>-boot-partition.img`: the same image padded to the exact size of the
  `boot` partition (100663296 bytes).

## Current state

`build.py` reproduces the base UEFI: Windows boot, main touch, Wi-Fi, buttons and multi-LUN Mass
Storage. The image in daily use comes from a newer build of the same tree (with the ACPI changes
for the GPU driver and the displays) and adds these SSDTs:

| SSDT | Purpose |
| --- | --- |
| `Q2QBATD`, `Q2QVBUS` | Battery driver; USB VBUS / USB-C role of the same driver |
| `Q2QBTUR` | Bluetooth UART and QCA6490 |
| `Q2QUSBH` | USB host (xHCI) |
| `Q2QCTBB` | Cover touch controller |
| `Q2QSSDD`, `Q2QGLNK`, `Q2QARPC`, `Q2QSCSN`, `Q2QSEN2` | Sensor DSP (SLPI): PIL, GLINK, FastRPC, sensor devices |
| `Q2QAMSS`, `Q2QMDSM`, `Q2QMDEP`, `Q2QMRFS`, `Q2QPDSR`, `Q2QIPA`, `Q2QPIPA` | Modem and IPA (mobile data) |
| `Q2QL1W` | LDO1_B vote for the USB-C DisplayPort PHY, with a one-name DSDT edit so the PEP loads it |

`tools/q2q_release_uefi.py` inserts compiled SSDTs into a built image (and replaces the DSDT when
needed); `tools/q2q_uefi_l1_candidate.py` applies the `Q2QL1W` step. Folding these into `build.py`
is pending.

The SSDTs compile with `iasl` and are added to the image as extra ACPI tables. Bluetooth also needs a
PEP with corrected clock data for the UART (`gcc_qupv3_wrap2_s4_clk`): with the BSP PEP, opening the
UART bug-checks (0x14E).
