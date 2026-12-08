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

Not yet run: the Geekbench GPU benchmark itself. The free version needs Internet for every run, and the test boots had
none.

## CPU

- Windows runs these cores without processor performance states ("PPM None"). The clocks are set by the firmware
  (EPSS/LMH), so power-plan settings change nothing.
- [`tools/benchmark/q2q_cpuplace.c`](../tools/benchmark/q2q_cpuplace.c) runs busy threads and logs which core they run
  on and how fast each core goes.
  - With the stock MADT (CPU 7 in the same efficiency class as CPU 4-6), Windows puts a single busy thread on the
    Cortex-A78 cores and almost never on the Cortex-X1.
  - Putting CPU 7 in its own class 2, as the MADT of the other Qualcomm SoCs with a prime core does, moves it to the X1
    82-89 % of the time.
  - With this integer-only loop and the SoC warm, the X1 ran at about the speed of an A78. The class change gave no
    gain here and is not used. Wider workloads (Geekbench) were not measured.
- With several big cores busy, the A78 cluster ran far below its single-core rate. Multi-core results depend strongly on
  temperature.

## Tools

| File | Purpose |
| --- | --- |
| `tools/benchmark/q2q_vk8_test.c` | Geekbench 7 Vulkan filter plus an 8-bit storage / int8 compute check against the CPU |
| `tools/benchmark/gen_q2q_vk8_spirv.py` | Hand-assembled SPIR-V for that test (no glslang needed) |
| `tools/benchmark/q2q_cpuplace.c` | Per-core placement and speed of busy threads |
| `tools/benchmark/q2q_wlanradio.c` | Read or set the Wi-Fi software radio state through the WLAN API (no network names or keys are printed) |
