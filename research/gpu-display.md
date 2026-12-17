# Adreno 660 and display bring-up

[Home](../README.md)

How GPU acceleration and the displays were brought up on the Fold3: design and main findings.

## Stack

```
 D3D11 app ──► q2qa660umd (Mesa d3d10umd + freedreno, ARM64X) ─┐
 D3D9–12 game ► DXVK / vkd3d-proton ─► turnip (Vulkan, ARM64X) ─┤
 OpenGL app ──► zink (WGL, ARM64X) ──► turnip ──────────────────┤
                                                                ▼
                     Q2qA660Pnp.sys — WDDM 2.4 miniport (kernel)
                       GPU: GMU / HFI power-up, ZAP, CP ringbuffer, SMMU, fences, DCVS, Task Manager temp/clock
                       Display: MDP scanout of both panels, vsync, DSI commands
```

- **Kernel driver.** Our own WDDM 2.4 miniport, started from the Adreno 610 driver of
  [topaz-woa](https://github.com/MakrSas/topaz-woa) and rewritten for the A660 and the Fold3
  panels. It exposes an msm-DRM-like interface (buffer objects, submits, fences) to user mode
  through WDDM escapes, so Mesa's freedreno and turnip drivers run with small Windows backends.
- **GPU power-up.** The GMU runs Qualcomm's original firmware from the installed BSP; the driver
  speaks HFI to it (version, performance and bandwidth tables, core start), loads the ZAP shader
  through the original PIL service and brings up the command processor. GPU memory is mapped
  through SMMU context banks owned by the driver.
- **User mode.** Mesa's D3D10/11 frontend (native D3D11, feature level 10_1), turnip (Vulkan) and
  zink (OpenGL 4.6). Each DLL is ARM64X: an ARM64 half for native processes and an ARM64EC half for
  emulated x64 processes. The Khronos loader is installed system-wide and finds the Adreno ICD
  through the adapter's `VulkanDriverName` value.
- **Direct3D 9/10/12.** DXVK and vkd3d-proton per game (the native driver has no D3D9 interface).

## Display

- The UEFI leaves both panels lit on the MDP (one shared framebuffer); the driver takes over its
  pipes instead of re-initialising the display.
- DWM flips are scanned out directly from physically contiguous primary buffers (VIG pipes + CTL
  flush after the buffer's fence); the CPU copy is only a fallback.
- The cover panel is a second VidPN source/target with its own EDID (physical size, so Windows picks
  100–125 % scaling) and its own refresh rate.
- 60/120 Hz: both panels run their 120 Hz mode; the selected Windows mode sets the vsync deadline,
  driven by a 0.5 ms display tick.
- Brightness for each panel goes through DSI DCS commands on its own DSI link.

## Findings that mattered

| Problem | Cause / fix | Effect |
| --- | --- | --- |
| Laggy window drag (16.8 ms/frame) | The D3D UMD flushed on every no-overwrite map (~50 submits per DWM frame); flush only before discard maps | 8.3 ms (120 fps) with both screens |
| Slow Vulkan / DXVK present | WSI copied each frame from write-combined memory; cacheable buffers + one `SetDIBitsToDevice` per frame | 1.5–3.3× faster present |
| Vulkan present not paced to the display | FIFO present waits for the real vblank of the window's screen | Vsync-paced Vulkan / DXVK games |
| Touch keyboard drawing glitches | Missing synchronisation of mapped buffers in the UMD | Fixed |
| GPU only after ~35 s | Early `DriverEntry` failed on a registry flush during boot; volatile key instead | GPU from the first frame |
| Incomplete WebGL canvases in browsers | 4× MSAA support enabled by default in the UMD | WebGL renders correctly (~85–95 fps) |
| High CPU in Chromium / ANGLE draw loops and sandboxed GPU processes | `UMD v33` (`q2q-mesa-chrome-perf-v33.patch`) + `UMD v34` (`q2q-mesa-sandbox-esc-v34.patch`, ARM64 + ARM64EC/x64 + x86): minimal `fd_dirty_3d_state` mask on rename, zero-wait `fd_pipe_fence_submitted` on `Flush()`, compiled-in sandbox-proof defaults (`SYNCMAP=5`, `UPDFLUSH=2`, `RENAME=1`, `FASTCLEAR=1`, `RTVALID=1`, `MERGESHARED=1`, `NOMARKER=1`), stack escape buffer, and user-mode short-circuit of 3 KMD no-op escapes (`CPU_FINI`, `MADVISE`, `SET_NAME`) | -55.3 % CPU ms/frame (2.35× fps) in CB/VB rename loops; -93.1 % settled 5-tab Chrome escape rate (`250.1 → 17.3 esc/s`, down from `9 000–23 865 esc/s` in sandboxed `v33`); 0 diff pixels across ARM64, x64 (ARM64EC), and x86 (WOW64) |
| GPU temperature missing in Task Manager | `h4r6e11tp2`: WDDM 2.4 (`0x9006`/`0x2400`), `DxgkDdiUpdateMonitorLinkInfo`, DIRQL-safe `DxgkDdiSetVidPnSourceAddressWithMultiPlaneOverlay` for path removal, and `ADAPTERPERFDATA` / `NODEPERFDATA` / `GPUVERSION` from live `tsens1` + DCVS | Live GPU temperature (°C) and clock (315–840 MHz) in Task Manager |

## External display (USB-C)

- The MAX77705 PD controller negotiates USB-PD and DisplayPort alt mode (Discover Identity / SVIDs /
  Modes, Configure, pin assignment D) through our battery/PD driver, which publishes the alt-mode
  state and HPD.
- The WDDM miniport adds a third VidPN child/target/source. It polls that state, reads the DPCD and
  EDID over AUX, trains the link (2 lanes) and scans out through its own MDP path
  (DMA pipe → layer mixer → ping-pong → DP interface), with extend and duplicate topologies.
- The PHY rails need the L1 LDO vote added to the UEFI ACPI; a small boot task checks the rails
  before the driver touches the PHY.

- Since `h4r6e1..e11` (2026-12-15/16): external DisplayPort primaries are adopted directly into the scan pool for DMA0 scanout (no per-frame CPU copy), full EDID (block 0 + CEA) modes up to 120 Hz are advertised with hardware-locked vsync pacing, CEA SVD VIC 63 `1080p120` is deduplicated against matching ~120 Hz DTDs, and `VidPnSourceId` is decoupled from `VidPnTargetId` across `Display.dll`'s compacted multi-posture topologies (`{1->0, 0->2}`, `{0->2, 1->1}`, `{0->2}`) with 1:1 DMA0 virtual desktop scaling plus direct physical mode switching (`ChangeDisplaySettingsExW`), nearest-Hz commit fallback, and `ModeIdx` link retraining.

## Open issues

- OpenGL through zink is slower than Vulkan in small windows.
- File Explorer and its context menu sometimes draw incorrectly.
- Signing for clean installs (currently a development certificate with test signing).
