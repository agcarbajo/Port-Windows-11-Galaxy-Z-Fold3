# Project status

[Home](../../README.md) | **English** | [Español](../Spanish/status.md)

- Device: **Samsung Galaxy Z Fold3 — SM-F926B / q2q**
- Last updated: **2026-12-16**
- Releases: none yet

✅ Working · ⚠️ Partial · ❌ Not working · ❔ Not tested

## Displays

| Feature | Status | Notes |
| --- | :---: | --- |
| Inner panel | ✅ | 120 Hz, 60/120 Hz selectable, brightness |
| Cover panel | ✅ | 120 Hz, 60/120 Hz selectable, brightness; own EDID (physical size), 100–125 % scaling; folded, the Windows brightness slider and rotation lock work |
| Extend / single screen | ✅ | Inner only, cover only and both, from Settings |
| Fold detection | ✅ | Windows switches between the inner and cover panels when folding / unfolding (cover in about 0.3 s) |
| External display (USB-C) | ✅ | Native DisplayPort alt mode (pin assignment D, 2 lanes) as a third screen; full EDID modes up to 120 Hz with hardware-locked vsync, resolution and refresh rate selectable in Settings; extend, duplicate, hot-plug |
| External display while folded | ✅ | The cover and external screens stay on; with the case closed over the cover, the external only |

## GPU (Adreno 660)

Own WDDM driver with a Mesa user-mode stack. Native Direct3D 11 (feature level 10_1), Direct3D
9–12 through DXVK / vkd3d-proton, Vulkan (turnip) and OpenGL 4.6 (zink), for ARM64, emulated x64
and 32-bit x86 processes. DWM, transparency and browser compositing run on the GPU. Details and the
per-game tool: [GPU driver and games](gpu-en.md).

Vulkan reports 8-bit storage and int8 (emulated on the Adreno 660), the features Geekbench 7 requires to list a
GPU. Geekbench 7 lists the GPU and completes its GPU (Vulkan) benchmark (1488). One workload (Feature Matching) fails
validation: it binds a 547 MiB storage buffer, and the A660 descriptors reach 256 MiB: [benchmarks](../../research/benchmarks.md).

## Touch

| Feature | Status | Notes |
| --- | :---: | --- |
| Inner display | ✅ | STM FTS over SPI, own ARM64 driver |
| Cover display | ✅ | |

## Sensors

| Feature | Status | Notes |
| --- | :---: | --- |
| Accelerometer / gyroscope | ✅ | Auto-rotation of the inner display |
| Magnetometer / compass | ⚠️ | Readings work; not calibrated |
| Ambient light | ✅ | Auto-brightness from each side's own sensor: open, the inner display with its sensor (Windows); folded, the cover with its sensor (q2qfold). Needs the patched qcSensors (`drivers/tools/make_qcsensors_q2q.py`) |
| Proximity | ✅ | |
| Hinge angle | ❌ | Not published by the sensor hub |
| Barometer | ❌ | |
| Fingerprint | ✅ | Windows Hello enrollment and unlock through Samsung's TrustZone app (`q2qfpadapter` 0.4.0, multi-template chunked identify and atomic template persistence); needs a Windows account with a PIN |

## Connectivity

| Feature | Status | Notes |
| --- | :---: | --- |
| Wi-Fi | ✅ | |
| Bluetooth | ✅ | |
| Mobile data | ✅ | 5G / LTE, physical SIM in slot 1 or slot 2 (picked automatically); eSIM not yet |
| GPS | ❌ | The driver loads but gets no fix |
| USB | ✅ | Host mode through USB-C hubs: keyboard, mouse, storage |

## Power

| Feature | Status | Notes |
| --- | :---: | --- |
| Battery | ✅ | Own driver for the MAX77705 fuel gauge; both packs reported as one battery; battery temperature from the PMIC ADC thermistor |
| Temperatures | ✅ | SoC sensors (TSENS) as ACPI thermal zones: `\_TZ.CPUL`, `CPUB`, `GPUS`, `NSPS`, `DDRM`, `MDMS`, `CAMS`, `VIDS`, `AOSS` (performance counter "Thermal Zone Information", WMI `MSAcpi_ThermalZoneTemperature`). Task Manager's GPU temperature needs a WDDM 2.4 driver: not available |
| Charging | ⚠️ | Charges from the PC cable and from a powered USB-C hub |
| Sleep / resume | ❔ | Hibernation disabled |

## Other hardware

| Feature | Status | Notes |
| --- | :---: | --- |
| Power / volume buttons | ✅ | |
| Storage (UFS) | ✅ | |
| Audio | ⚠️ | Microphone works (main mic, own driver on the ADSP, normal capture endpoint); speakers not working yet |
| Cameras | ❔ | |
| S Pen | ✅ | Inner display; own driver |

## Known issues

- After long periods in TWRP, the USB-C controller sometimes fails to negotiate with a hub until
  Android has been booted once.
- Drivers are signed with a development certificate: test signing must stay enabled.
- Fixed on 2026-12-06: the 2-10 s freezes with several heavy apps open (DWM running out of GPU memory).
  The fix is in the ARM64, ARM64EC (x64 apps) and x86 builds of the D3D driver.
