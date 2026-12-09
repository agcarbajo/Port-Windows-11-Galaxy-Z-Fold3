# Benchmarks: Geekbench 7 GPU detection and CPU scheduling

Notes from 2026-12-08. Device: SM-F926B (Snapdragon 888, Adreno 660), Windows 11 ARM64, Geekbench 7.1.0 (ARM64 build).

## Why Geekbench said "No compatible GPUs found"

On Windows, Geekbench 7 offers OpenCL and Vulkan for its GPU benchmark. There is no OpenCL driver for the Adreno 660 in
this port, so only Vulkan matters.

The Vulkan path itself worked:

- The system loader is in `System32\vulkan-1.dll`.
- The ICD is registered through the display adapter's `VulkanDriverName`.
- Geekbench's own process loads the loader, finds `q2qa660vk.json` and creates a device on "Turnip Adreno (TM) 660"
  (loader log with `VK_LOADER_DEBUG`).

The app then drops the device. Static analysis of the app's device list showed the cause. Every Vulkan device is opened,
and kept only if it reports both of these:

- `storageBuffer8BitAccess` and `shaderInt8` (`VkPhysicalDeviceVulkan12Features`);
- `storageBuffer16BitAccess` and `shaderInt16`.

`VK_KHR_external_memory_host` and `VK_KHR_cooperative_matrix` are optional.

Turnip exposes the 16-bit pair on the Adreno 660, but not the 8-bit one. In Mesa, 8-bit storage is an a7xx feature
(`a7xx.storage_8bit`): a6xx has no native 8-bit access to storage buffers through its image/buffer instructions.

## 8-bit storage and int8 on a6xx

[`gpu/mesa/q2q-turnip-a6xx-8bit.patch`](../gpu/mesa/q2q-turnip-a6xx-8bit.patch) applies on top of `q2q-mesa.patch`. It
exposes `VK_KHR_8bit_storage`, `storageBuffer8BitAccess` and `shaderInt8` when the GPU has no native 8-bit storage. The
shaders are lowered in turnip before ir3:

| Access | Lowering |
| --- | --- |
| 8-bit loads from storage buffers and shared memory | 32-bit loads, then the bytes are extracted |
| 8-bit stores to storage buffers and shared memory | A pair of 32-bit atomics on the containing dword: `and` clears the bytes, `or` sets them. Bytes written by other invocations are kept |
| 8-bit global memory (buffer device address) | Left native: `ldg`/`stg` take 8-bit types on a6xx |
| 8-bit ALU, phis and subgroup operations | Done at 16 bits |

The first version also lowered global memory. vkd3d-proton (D3D12) then aborted in ir3. As soon as 8-bit storage,
`shaderInt16` and `shaderInt64` are present, vkd3d-proton builds its GDeflate (DirectStorage) shader, and global atomics
from that lowering are not emitted by ir3 on a6xx. The NIR dump is behind the environment variable `Q2Q_TU8_DEBUG`.

Checks on the phone (ARM64 half of the ICD, boot-time A/B against the previous build):

- [`tools/benchmark/q2q_vk8_test.c`](../tools/benchmark/q2q_vk8_test.c) applies Geekbench's filter: compatible. A compute
  shader with 8-bit loads, 8-bit stores into neighbouring bytes and int8 math gave 0 wrong values in 25 rounds of 4096
  invocations. The SPIR-V is hand-assembled by [`gen_q2q_vk8_spirv.py`](../tools/benchmark/gen_q2q_vk8_spirv.py).
- OpenGL (zink) and DXVK D3D11 behaved like the previous build. vkd3d-proton D3D12 also passed, including device
  creation with the GDeflate shader. No application crashes, TDRs or bugchecks.

## Geekbench GPU (Vulkan) runs

The free version needs Internet for every run; the runs below went over mobile data, from the command line in session 0.

| Driver | GPU score | Errors |
| --- | --- | --- |
| 8-bit storage only | 350-362 | `allocate_buffer` -2 once, `vkQueueSubmit` -4 (device lost) twice |
| + KMD limits ([`q2q-turnip-kmd-limits.patch`](../gpu/mesa/q2q-turnip-kmd-limits.patch)) | 1439 | `allocate_buffer` -2 once |
| + KMD buffers up to 768 MiB | 1471 | Feature Matching (ORB) fails validation |
| + buffer count clamp ([`q2q-turnip-a660-buffer-count.patch`](../gpu/mesa/q2q-turnip-a660-buffer-count.patch)) | **1488** | Feature Matching (ORB) fails validation |

Error traces added to turnip showed the cause:

- The q2q KMD refuses, without logging it, a submit with more than 512 command buffers or more than 4096 buffers. Turnip
  turned that into "device lost". Geekbench sent submits with 1000 commands and with 5387 buffers.
- Turnip now splits such a submit into several in order (the wait semaphores on the first, the signals on the last). With
  more than 4096 buffers each part lists only the buffers its commands use, plus the implicitly synchronised ones. The
  KMD keeps every buffer mapped and uses the list only for bookkeeping. Vulkan apps may free memory only after the GPU is
  done with it, so that bookkeeping is not needed for the other buffers.
- Turnip also reports the KMD's real limits: 256 MiB per allocation and a 2 GiB heap, instead of 4 GiB and 9 GiB.
- One workload asks for a 547 MiB buffer. The KMD now accepts single buffers of up to 768 MiB. A test allocated 547 MiB,
  filled it on the GPU and checked it from the CPU. It also held 700 MiB while D3D11, D3D12 and OpenGL ran, and DWM stayed
  up.
- That workload, Feature Matching (ORB), now runs but fails Geekbench's validation: the GPU finds 0 features, the CPU 180.
  - Cause: on the A660 a buffer descriptor counts at most 2^27 elements. Geekbench binds the 547 MiB buffer as one storage
    buffer, larger than the 128 MiB `maxStorageBufferRange`, and the count wrapped. Only the first 35 MiB were readable.
  - Turnip now clamps the count, so the first 256 MiB read correctly; that is still not enough for ORB.
  - A full fix would need turnip to reach such buffers through their address (global memory) instead of a descriptor.

A same-boot A/B against the previous build showed no regression in OpenGL (zink), DXVK D3D11 and vkd3d-proton D3D12.

## CPU

- Windows runs these cores without processor performance states ("PPM None"). The clocks are set by the firmware
  (EPSS/LMH), so power-plan settings change nothing.
- [`tools/benchmark/q2q_cpuplace.c`](../tools/benchmark/q2q_cpuplace.c) runs busy threads and logs which core they run
  on and how fast each core goes.
  - With the stock MADT (CPU 7 in the same efficiency class as CPU 4-6), Windows puts a single busy thread on the
    Cortex-A78 cores and almost never on the Cortex-X1.
  - Putting CPU 7 in its own class 2, as the MADT of the other Qualcomm SoCs with a prime core does, moves it to the X1
    82-99 % of the time.
  - With this integer-only loop and the SoC warm, the X1 ran at about the speed of an A78.
- With several big cores busy, the A78 cluster ran far below its single-core rate. Multi-core results depend strongly on
  temperature.
- The real clocks, read from the CPU frequency hardware (EPSS) by the GPU driver's read-only monitor: Cortex-A55 1804.8 MHz
  (its maximum), Cortex-A78 2342-2419 MHz (maximum 2419.2), Cortex-X1 2688-2767 MHz under one busy thread (maximum 2841.6).
  The firmware runs all three clusters at or near their maximum. The 1498 MHz that Windows reports is the boot value.
- With CPU 7 in class 2, Windows' `GetLogicalProcessorInformationEx` still reports classes 0 and 1 only, so Geekbench
  still shows 2 clusters, but the scheduler does use the X1 first.
- Geekbench 7 CPU, both runs started cold (the X1 at about 40 C in recovery):

  | UEFI | Single-Core | Multi-Core |
  | --- | --- | --- |
  | stock MADT | 844 | 2844 |
  | CPU 7 in class 2 | 980 | 2917 |

  Second pair, daily run first: 846 / 2908 (stock) and 987 / 2906 (class 2). Single-Core is +16-17 % in both pairs;
  Multi-Core does not change. A run started hot (85 C) gave 700 / 2099.

## Tools

| File | Purpose |
| --- | --- |
| `tools/benchmark/q2q_vk8_test.c` | Geekbench 7 Vulkan filter plus an 8-bit storage / int8 compute check against the CPU |
| `tools/benchmark/gen_q2q_vk8_spirv.py` | Hand-assembled SPIR-V for that test (no glslang needed) |
| `tools/benchmark/q2q_cpuplace.c` | Per-core placement and speed of busy threads |
| `tools/benchmark/q2q_wlanradio.c` | Read or set the Wi-Fi software radio state through the WLAN API (no network names or keys are printed) |
