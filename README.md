# Windows on the Samsung Galaxy Z Fold3

Windows 11 ARM64 on the **Samsung Galaxy Z Fold3 5G (SM-F926B, `q2q`, Snapdragon 888 / Adreno 660)**.
Windows boots from a Mu-Silicium UEFI in the `boot` partition; TWRP stays in `recovery`, and Android
can be kept for dual boot.

The Adreno 660 runs on our own WDDM driver with a Mesa user-mode stack (Direct3D 9–12, Vulkan,
OpenGL; ARM64, emulated x64 and 32-bit x86).

**English** | [Español (estado)](guides/Spanish/status.md)

> [!WARNING]
> Only the **SM-F926B (`q2q`)** is supported. Other Fold3 variants use different firmware and are untested.
> This is a development project: follow every step carefully, at your own risk.

## Status

✅ Working · ⚠️ Partial · ❌ Not working · ❔ Not tested

| Hardware | Status | Notes |
| --- | :---: | --- |
| Boot / UEFI | ✅ | Mu-Silicium UEFI in `boot`, TWRP in `recovery` (Volume+ menu entry) |
| Inner display | ✅ | 60/120 Hz, brightness |
| Cover display | ✅ | 60/120 Hz, brightness, rotation lock |
| External display (USB-C) | ✅ | DisplayPort alt mode up to 120 Hz; extend, duplicate, hot-plug |
| GPU (Adreno 660) | ✅ | Own WDDM driver; Direct3D 9–12, Vulkan and OpenGL |
| NPU | ❌ | |
| Inner touch | ✅ | |
| Cover touch | ✅ | |
| Fold detection | ✅ | Switches panels automatically (~0.3 s) |
| Rotation | ✅ | Auto-rotation |
| Ambient light | ✅ | Auto-brightness on both displays |
| Proximity | ✅ | |
| Wi-Fi | ✅ | |
| Bluetooth | ✅ | |
| Mobile data | ✅ | 5G / LTE on SIM 1 or 2; eSIM pending ([notes](research/cellular-sim.md)) |
| GPS | ❌ | No fix yet |
| USB | ✅ | Host mode (hubs, peripherals) |
| Battery | ✅ | Combined dual-pack level and temperature |
| Temperatures | ✅ | SoC thermal zones; GPU temperature and clock in Task Manager |
| Charging | ⚠️ | USB cable and powered USB-C hubs |
| Buttons | ✅ | Power and volume |
| Storage (UFS) | ✅ | |
| Audio | ⚠️ | Microphone only; speakers not working yet |
| Cameras | ⚠️ | In progress: all 5 sensors enumerated, no capture yet ([notes](research/cameras.md)) |
| Fingerprint | ✅ | Windows Hello enrollment and unlock |
| S Pen | ✅ | Inner display |
| Sleep / resume | ❔ | Hibernation disabled |

The source code is in this repository; the ready-to-install driver package and installation guide are not published yet. Details per subsystem:
[Project status](guides/English/status.md).

## Guides

- [Project status](guides/English/status.md)
- Installation (pending)
- [Updating the UEFI](guides/English/update-uefi-en.md)
- [Installing the drivers](drivers/README.md)
- [GPU driver and games](guides/English/gpu-en.md)
- [Returning to TWRP](guides/English/twrp-en.md)

## Repository layout

| Folder | Contents |
| --- | --- |
| [`uefi/`](uefi) | UEFI build (source in the `q2q` branch of the Mu-Silicium fork), ACPI tables (DSDT and SSDTs) |
| [`drivers/`](drivers) | Driver sources (GPU / display, touch, battery and USB-C, fold), definition and offline installer |
| [`gpu/mesa/`](gpu/mesa) | Mesa patch and build options for the D3D10/11, Vulkan and OpenGL user-mode drivers |
| [`services/`](services) | Boot tasks for mobile data, sensors, the USB-C display and DWM |
| [`install/`](install) | Clean install scripts (offline install, first boot, BCD) |
| [`apps/woa-helper-q2q/`](apps/woa-helper-q2q) | Dual boot: Android app and the Windows "Switch to Android" tool |
| [`tools/`](tools) | Firmware include generator for the GPU driver |
| [`guides/`](guides) | Status page and guides |
| [`research/`](research) | Technical notes: GPU / display bring-up, cameras, fingerprint, cellular, audio, automatic return to TWRP |

## Maintainer

[agcarbajo](https://github.com/agcarbajo)

## Credits

Keep in mind project has been made with the help of agentic AIs (codex and claude code), so some things might not be done in the best possible way.
- [Project Silicium](https://github.com/Project-Silicium) — Mu-Silicium UEFI and Silicium-ACPI
- [Project Mu](https://github.com/microsoft/mu) / [EDK2](https://github.com/tianocore/edk2) — UEFI base
- [WOA-Project](https://github.com/WOA-Project) — Lahaina silicon drivers and DriverUpdater
- [Ost268](https://github.com/Ost268) — Galaxy Z Fold3 driver package (`windows_oem_samsung_q2q`)
- [map220v](https://github.com/map220v) — `fts5cu56a-driver`, base of the touch driver
- [MakrSas/topaz-woa](https://github.com/MakrSas/topaz-woa) — Adreno WDDM driver and Mesa D3D bridge our GPU driver started from
- [Mesa](https://gitlab.freedesktop.org/mesa/mesa) — freedreno, turnip, zink and the D3D10/11 user-mode frontend
- [DXVK](https://github.com/doitsujin/dxvk) and [vkd3d-proton](https://github.com/HansKristian-Work/vkd3d-proton) — Direct3D 9–12 over Vulkan
- [Khronos Vulkan-Loader](https://github.com/KhronosGroup/Vulkan-Loader)
- [erdilS/Port-Windows-11-Xiaomi-Pad-5](https://github.com/erdilS/Port-Windows-11-Xiaomi-Pad-5) — layout of this repository and its guides

Thanks to everyone who helped with drivers, UEFI and testing.
