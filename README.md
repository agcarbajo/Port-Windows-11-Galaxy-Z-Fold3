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
| Boot / UEFI | ✅ | Mu-Silicium UEFI in `boot`, TWRP kept in `recovery`, Volume+ boot menu includes `Reboot to recovery (TWRP)` |
| Inner display | ✅ | 120 Hz (60/120 Hz selectable), brightness |
| Cover display | ✅ | 120 Hz (60/120 Hz selectable), brightness; folded, the Windows brightness slider and rotation lock work |
| External display (USB-C) | ✅ | Native DisplayPort alt mode as a third screen (up to 120 Hz, full EDID modes, resolution and refresh rate selectable in Settings); extend, duplicate, hot-plug. Folded: cover and external, or external only with the case closed |
| GPU (Adreno 660) | ✅ | Own WDDM driver; Direct3D 9–12, Vulkan and OpenGL |
| Inner touch | ✅ | |
| Cover touch | ✅ | |
| Fold detection | ✅ | Switches to the cover in about 0.3 s when folding |
| Rotation | ✅ | Auto-rotation from the accelerometer / gyroscope |
| Ambient light | ✅ | Auto-brightness on both displays, each from its own light sensor |
| Proximity | ✅ | |
| Wi-Fi | ✅ | |
| Bluetooth | ✅ | |
| Mobile data | ✅ | 5G / LTE, SIM in slot 1 or slot 2, picked automatically (eSIM not yet: [notes](research/cellular-sim.md)) |
| GPS | ❌ | The driver loads but gets no fix |
| USB | ✅ | Host mode: hubs, keyboard, mouse |
| Battery | ✅ | Both packs reported as one battery; battery temperature |
| Temperatures | ✅ | CPU, GPU, NPU, memory, modem and camera sensors as Windows thermal zones; live Adreno 660 GPU temperature and clock in Task Manager (WDDM 2.4) |
| Charging | ⚠️ | From the PC cable and from a powered USB-C hub |
| Buttons | ✅ | Power, volume up, volume down |
| Storage (UFS) | ✅ | |
| Audio | ❔ | |
| Cameras | ⚠️ | Bring-up in progress: all 5 sensors powered/ID-verified and enumerated in Windows (`10/10` PnP `OK`), inner OLED UDC self-mask active, ISP streaming IRQs active; user-mode frame delivery still pending ([notes](research/cameras.md)) |
| Fingerprint | ✅ | Windows Hello: enrollment from Settings and unlock, on Samsung's TrustZone app; needs an account with a PIN |
| S Pen | ❔ | |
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
