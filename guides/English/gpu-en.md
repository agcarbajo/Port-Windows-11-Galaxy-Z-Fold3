# GPU driver and games

[Home](../../README.md)

> [!NOTE]
> The built driver package is not published yet. The sources are in
> [`drivers/src/q2qa660`](../../drivers/src/q2qa660) and [`gpu/mesa`](../../gpu/mesa).

## What the package contains

| Component | Purpose |
| --- | --- |
| `Q2qA660Pnp.sys` | WDDM 2.4 display miniport: GPU, inner/cover/USB-C DisplayPort displays, vsync, brightness, 60/120 Hz, live Task Manager GPU temperature and clock |
| `q2qa660umd*.dll` + `umd.env` | Direct3D 10/11 user-mode driver (Mesa freedreno `v33`), ARM64X for ARM64 and x64 processes, plus `C:\ProgramData\topaz\umd.env` |
| `q2qa660vk*.dll` | Vulkan driver (Mesa turnip), ARM64X |
| `q2qa660gl*.dll` | OpenGL 4.6 (Mesa zink over Vulkan), ARM64X |
| `vulkan-1.dll` | Khronos Vulkan loader for ARM64 and x64 processes, copied to `System32` |
| `tools\q2q-game-dx.cmd` | Per-game DXVK / vkd3d-proton installer |

The GPU firmware (GMU, SQE, ZAP) is not part of the package: it is loaded from the Qualcomm
driver set installed by [`drivers/`](../../drivers/README.md).

## Requirements

- Windows installed with the q2q driver set ([drivers/README.md](../../drivers/README.md)).
- Test signing enabled in the phone's BCD (`testsigning on`): the package is signed with a
  development certificate.

## Install

From an administrator terminal **on the phone**:

```cmd
pnputil /add-driver <package folder>\q2qa660gpu.inf /install
```

Or offline from the PC, with the phone's Windows partition mounted as `X:`:

```cmd
dism /Image:X:\ /Add-Driver /Driver:<package folder>\q2qa660gpu.inf
```

After a reboot, Task Manager → Performance shows **GPU 0 – Adreno 660**. If another Vulkan runtime
already installed `System32\vulkan-1.dll`, the package keeps it; check with
`tools\q2q-game-dx.cmd -Game <any exe> -Status`.

**Update:** install the new package the same way; Windows selects the newer driver version.
**Remove:** `pnputil /delete-driver oemNN.inf /uninstall` (find `oemNN.inf` with
`pnputil /enum-drivers`). The three loader files in `System32` are left in place.

## Displays

- Refresh rate: Settings → System → Display → *(screen)* → Advanced display → 60 Hz / 120 Hz.
- Both panels are separate displays: use *Extend*, *Show only on 1* or *Show only on 2*.
- An external monitor on USB-C (DisplayPort alt mode) appears as a third display.

## Games

Native Direct3D 11 (feature level 10_1), Vulkan and OpenGL work system-wide. Direct3D 9, 10, 11
(feature level 11_1) and 12 games use DXVK / vkd3d-proton next to the game executable:

```cmd
tools\q2q-game-dx.cmd -Game "D:\Games\Foo\Foo.exe" -Install
tools\q2q-game-dx.cmd -Game "D:\Games\Foo\Foo.exe" -Status
tools\q2q-game-dx.cmd -Game "D:\Games\Foo\Foo.exe" -Uninstall
```

| Option | Values |
| --- | --- |
| `-Api` | `dxvk` (D3D9/10/11), `vkd3d` (D3D12), `both` (default) |
| `-Arch` | `auto` (from the exe header, default), `arm64`, `x64` |
| `-WithLoader` | also put a Vulkan loader next to the game (only if the system loader is missing) |

The tool changes nothing outside the game folder and needs no registry edits. Files it replaces
are kept in `<game>\.q2q-backup\` and restored by `-Uninstall`.

32-bit x86 games are supported: the package includes x86 builds of the D3D11 and Vulkan drivers.

## Browsers and desktop performance

- **Generic D3D11 / ANGLE optimization (`UMD v33` + `umd.env`):** installed system-wide by `q2qa660gpu.inf` (`C:\ProgramData\topaz\umd.env` with `TOPAZ_RENAME=1`, `TOPAZ_NOMARKER=1`, `TOPAZ_MERGESHARED=1`, `TOPAZ_RTVALID=1`). Nothing is hardcoded for a specific browser: every Chromium-based browser (Chrome, Edge, Brave, Vivaldi, Opera), Electron app (VS Code, Discord, Steam), Firefox (WebRender D3D11), and DWM benefits automatically on any clean installation.
- **Optional Windows Defender browser startup tip:** on ARM64 Windows, Defender (`MsMpEng.exe`) can spike CPU when a browser opens hundreds of internal `.pak`, cache, and extension files at startup. To keep real-time protection active on downloaded files, do **not** use process exclusions (`-ExclusionProcess`) and do **not** exclude `Downloads`. Optionally, from an elevated PowerShell prompt on any clean install, you can exclude only the installed program and profile folders of your Chromium browsers:

```powershell
$paths = @(
  "$env:ProgramFiles\Google\Chrome",
  "${env:ProgramFiles(x86)}\Google",
  "$env:LOCALAPPDATA\Google\Chrome",
  "${env:ProgramFiles(x86)}\Microsoft\Edge",
  "$env:ProgramFiles\Microsoft\Edge",
  "$env:LOCALAPPDATA\Microsoft\Edge",
  "$env:ProgramFiles\BraveSoftware\Brave-Browser",
  "$env:LOCALAPPDATA\BraveSoftware\Brave-Browser",
  "$env:ProgramFiles\Vivaldi",
  "$env:LOCALAPPDATA\Vivaldi",
  "$env:LOCALAPPDATA\Programs\Opera",
  "$env:LOCALAPPDATA\Opera Software"
) | Where-Object { $_ -and (Test-Path -LiteralPath $_) }
if ($paths.Count) { Add-MpPreference -ExclusionPath $paths }
```

To revert: `Remove-MpPreference -ExclusionPath $paths`.
