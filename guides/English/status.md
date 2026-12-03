# Project status

[Home](../../README.md) | **English** | [Español](../Spanish/status.md)

- Device: **Samsung Galaxy Z Fold3 — SM-F926B / q2q**
- Last updated: **2026-12-03**
- Releases: none yet

✅ Working · ⚠️ Partial · ❌ Not working · ❔ Not tested

## Displays

| Feature | Status | Notes |
| --- | :---: | --- |
| Inner panel | ✅ | 120 Hz, 60/120 Hz selectable, brightness |
| Cover panel | ✅ | 120 Hz, 60/120 Hz selectable, brightness; own EDID (physical size), 100–125 % scaling |
| Extend / single screen | ✅ | Inner only, cover only and both, from Settings |
| Fold detection | ✅ | Windows switches between the inner and cover panels when folding / unfolding |
| External display (USB-C) | ✅ | Native DisplayPort alt mode (pin assignment D, 2 lanes) as a third screen, 1080p; extend and duplicate; unplug / replug works |
| External display while folded | ⚠️ | The external screen keeps the inner panel's mode and cannot be changed or turned off |

## GPU (Adreno 660)

Own WDDM driver with a Mesa user-mode stack. Native Direct3D 11 (feature level 10_1), Direct3D
9–12 through DXVK / vkd3d-proton, Vulkan (turnip) and OpenGL 4.6 (zink), for ARM64, emulated x64
and 32-bit x86 processes. DWM, transparency and browser compositing run on the GPU. Details and the
per-game tool: [GPU driver and games](gpu-en.md).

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
| Ambient light | ⚠️ | Inner display auto-brightness works; the cover sensor is not read yet |
| Proximity | ✅ | |
| Hinge angle | ❌ | Not published by the sensor hub |
| Barometer | ❌ | |
| Fingerprint | ❌ | |

## Connectivity

| Feature | Status | Notes |
| --- | :---: | --- |
| Wi-Fi | ✅ | |
| Bluetooth | ✅ | |
| Mobile data | ✅ | 5G / LTE |
| GPS | ❌ | The driver loads but gets no fix |
| USB | ✅ | Host mode through USB-C hubs: keyboard, mouse, storage |

## Power

| Feature | Status | Notes |
| --- | :---: | --- |
| Battery | ✅ | Own driver for the MAX77705 fuel gauge; both packs reported as one battery |
| Charging | ❌ | Does not charge from a powered USB-C hub; battery drains fast with an external screen |
| Sleep / resume | ❔ | Hibernation disabled |

## Other hardware

| Feature | Status | Notes |
| --- | :---: | --- |
| Power / volume buttons | ✅ | |
| Storage (UFS) | ✅ | |
| Audio | ❔ | |
| Cameras | ❔ | |
| S Pen | ❔ | |

## Known issues

- Folding the phone with an external screen connected leaves that screen in the inner panel's mode.
- No charging; with an external screen and a hub the battery drains in well under an hour.
- After long periods in TWRP, the USB-C controller sometimes fails to negotiate with a hub until
  Android has been booted once.
- File Explorer and its context menu sometimes draw incorrectly.
- Drivers are signed with a development certificate: test signing must stay enabled.
