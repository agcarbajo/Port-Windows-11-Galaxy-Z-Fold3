# Mesa user-mode stack

`q2q-mesa.patch` holds all our Mesa changes as one patch against upstream Mesa
`62f1e49a1eb3a408f748725326fe53447887f97d`. It includes the WDDM backend from
[topaz-woa](https://github.com/MakrSas/topaz-woa) (`src/freedreno/drm/wddm`, `tu_knl_wddm.cc`,
`topaz_wddm.cpp`) and our changes on top: A660 support, MSAA, ARM64EC, buffer renaming and flush
fixes in the D3D10/11 frontend, submit merging, geometry shaders in `tgsi_to_nir`, kernel resources of
destroyed shared or opened surfaces given back with `pfnDeallocateCb` (`TOPAZ_DEALLOC`, on unless set to 0), the turnip
Win32 WSI (vsync pacing, cacheable present buffers), zink fixes.

```sh
git clone https://gitlab.freedesktop.org/mesa/mesa.git
cd mesa
git checkout 62f1e49a1eb3a408f748725326fe53447887f97d
git apply ../q2q-mesa.patch
```

## Builds

All builds use clang-cl, `--buildtype=release -Ddebug=true -Dplatforms=windows -Db_vscrt=mt
-Dzlib:default_library=static -Dllvm=disabled -Dzstd=disabled -Dshader-cache=disabled -Dgles1=disabled
-Dgles2=disabled -Dbuild-tests=false`, plus:

| Library | Options |
| --- | --- |
| D3D10/11 UMD (`q2q_a660_d3d10`) | `-Dgallium-drivers=freedreno -Dgallium-d3d10umd=true -Dgallium-d3d10-dll-name=q2q_a660_d3d10 -Dvulkan-drivers= -Dshared-glapi=enabled -Dopengl=false` |
| Vulkan (turnip) | `-Dgallium-drivers=freedreno -Dgallium-d3d10umd=false -Dvulkan-drivers=freedreno -Dshared-glapi=enabled -Dopengl=false` |
| OpenGL (zink, WGL) | `-Dgallium-drivers=zink -Dgallium-d3d10umd=false -Dvulkan-drivers= -Dshared-glapi=disabled -Dopengl=true -Dgallium-wgl-dll-name=q2qa660gl -Dmicrosoft-clc=disabled -Dspirv-to-dxil=false` |

Each library is built for ARM64, ARM64EC (`--cross-file cross-arm64ec.ini`, with
`arwrap_arm64ec.py` as the static library tool) and x86. The ARM64 and ARM64EC builds are linked
into one ARM64X DLL so that native and emulated x64 processes load the same file.

## 8-bit storage on a6xx

`q2q-turnip-a6xx-8bit.patch` (applies on top of `q2q-mesa.patch`) exposes `VK_KHR_8bit_storage`,
`storageBuffer8BitAccess` and `shaderInt8` on the Adreno 660, which has no native 8-bit access to storage buffers.

- 8-bit loads from storage buffers and shared memory become 32-bit loads.
- 8-bit stores become a pair of 32-bit atomics (`and` then `or`) on the containing dword.
- Global memory stays native.
- 8-bit ALU runs at 16 bits.

Geekbench 7 lists a Vulkan GPU only with these features. Details and checks in
[`research/benchmarks.md`](../../research/benchmarks.md).

## Submits and memory within the KMD limits

`q2q-turnip-kmd-limits.patch` (on top of the 8-bit patch):

- Submits with more than 512 command buffers, or more than 4096 buffers, are split into several in order. These limits
  are the q2q KMD's.
- The memory limits reported are the KMD's: 256 MiB per allocation and a 2 GiB heap.
- Error paths print a short `q2q-tu:` / `q2q-vk:` line to stderr.

`q2q-turnip-a660-buffer-count.patch` (on top of the previous one): an A660 buffer descriptor counts at most 2^27
elements. A larger binding (beyond `maxStorageBufferRange`) is clamped to that count instead of wrapping.

## D3D10/11 Chromium / ANGLE CPU optimization (`v33` -> `v34`)

`q2q-mesa-chrome-perf-v33.patch` (applies on top of `q2q-mesa.patch`):

- `src/gallium/frontends/d3d10umd/Device.cpp` (`Flush` and `DestroyDevice`): submits deferred shared-BO batches to the KMD ring via `fd_pipe_fence_submitted` without waiting for GPU completion (controlled by `TOPAZ_FLUSHSUBMIT`, on by default), allowing `TOPAZ_MERGESHARED=1` globally across Chromium/ANGLE and DWM with exact cross-device synchronization.
- `src/gallium/drivers/freedreno/freedreno_resource.c` (`fd_resource_q2q_rename_buffer`): marks only the `fd_dirty_3d_state` bits relevant to the renamed buffer's bind flags (`CONST` / `VERTEX` / `INDEX` / `SHADER_BUFFER` / `SAMPLER_VIEW` / `STREAM_OUTPUT`, controlled by `TOPAZ_RENAMEDIRTY`, on by default) instead of dirtying all 3D pipeline state on every `MAP_WRITE_DISCARD`.
- On-device A/B (`q2q_angle_bench`, 200 frames × 400 per-draw CB/VB renames): cuts CPU time per frame by 55.3 % (2.969 → 1.328 ms/frame, 317.9 → 748.3 fps) while preserving 100 % pixel accuracy across single-device and cross-device shared-texture compositing.

`q2q-mesa-sandbox-esc-v34.patch` (applies on top of `v33`; built for **ARM64**, **ARM64EC / x64**, and **x86 / WOW64**):

- **Sandbox-proof compiled-in defaults:** Chromium's restricted GPU process (`--type=gpu-process`) cannot read `C:\ProgramData\topaz\umd.env` and strips custom environment variables, so `v33` silently fell back to unoptimized defaults inside Chrome/Edge/Electron GPU processes. `v34` compiles the proven production defaults directly into the UMD (all still overridable via `=0` or env): `TOPAZ_SYNCMAP=5`, `TOPAZ_UPDFLUSH=2`, `TOPAZ_RENAME=1`, `TOPAZ_FASTCLEAR=1` (`pipe->clear()` / `fd6_clear`, avoiding an extra `u_blitter` batch and GMEM restore), `TOPAZ_RTVALID=1`, `TOPAZ_MERGESHARED=1`, and `TOPAZ_NOMARKER=1`.
- **Zero-heap stack escapes & KMD no-op short-circuits:** `fd_wddm.c:esc()` replaces per-ioctl `calloc(1, 1040)` + `free()` with a stack-allocated `struct topazgpu_escape`, and short-circuits in user mode (unless `TOPAZ_KNOOP=1`) the three escapes that are proven no-ops in the q2q KMD (`DRM_MSM_GEM_CPU_FINI`, `DRM_MSM_GEM_MADVISE` returning `retained = 1`, and `DRM_MSM_GEM_INFO` `SET_NAME`/`SET_METADATA`, also skipping `vsnprintf` in `msm_bo_set_name`).
- **On-device verification (`prf1`, `prf2`, `prf3`):** 0 diff pixels vs WARP on ARM64 and x64 (ARM64EC) `q2q_textest` plus `PASS` on x86 (WOW64) `q2qgathertest_x86`; cuts 5-tab Chrome settled escape rate by **93.1 %** (`250.1 → 17.3 esc/s`, down from `9 000–23 865 esc/s` in sandboxed `v33`) and keeps 5-tab Chrome settled CPU at ~2 % of the 8-core SoC (~49 °C GPU).

## Driver version (version resource)

DXGI reports the file version of the DLL named in `UserModeDriverName` (the ARM64X forwarder
`q2qa660umd.dll`) as the driver version. The forwarder has no version resource, so it is 0.0.0.0, and
Chromium (Chrome, Edge, Electron apps, Steam) keeps GPU rasterization off: it allows it on Qualcomm
GPUs only from 31.0.2.0 (`software_rendering_list.json`, entry 122). `q2qa660umd-version.rc`
(31.0.2.1), linked in with the forwarder, turns it on; in repeated A/B testing (including with `v34`),
Skia Ganesh GPU rasterization on FL 10_1 caused missing SVG/vector UI icons in Chrome without improving
CPU usage, so the 0.0.0.0 forwarder remains the default.

## Runtime defaults

Since `v34`, the production defaults below are compiled into all three UMD architectures (`ARM64`,
`ARM64EC`, `x86`) so they apply even inside sandboxed processes that cannot read
`C:\ProgramData\topaz\umd.env`. `umd.env` (`NAME=VALUE` lines) remains supported for runtime overrides:

| Setting | Effect |
| --- | --- |
| `TOPAZ_SYNCMAP=5` | Buffer rename on `MAP_WRITE_DISCARD` (default in `v34`) |
| `TOPAZ_UPDFLUSH=2` | Flush strategy on `UpdateSubresource` (default in `v34`) |
| `TOPAZ_RENAME=1` | Whole-buffer overwrites get new pages instead of a flush, also in DWM (default in `v34`) |
| `TOPAZ_FASTCLEAR=1` | Fast `pipe->clear()` / `fd6_clear` path skipping `u_blitter` batch + GMEM restore (default in `v34`) |
| `TOPAZ_NOMARKER=1` | No scheduler marker before each GPU submit (default in `v34`) |
| `TOPAZ_MERGESHARED=1` | Submits touching shared surfaces are merged globally across Chromium/ANGLE and DWM (default in `v34`) |
| `TOPAZ_RTVALID=1` | Render targets are always restored into GMEM (fixes ghost icons and dotted rows in app windows; default in `v34`) |
