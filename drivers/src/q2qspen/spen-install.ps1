# q2q 2026-12-06 spen-install (S Pen front): adds the signed q2qspen package to the driver store and creates ONE
# root-enumerated device Root\Q2QSPEN for it (SetupDiCreateDeviceInfo + DIF_REGISTERDEVICE + UpdateDriverForPlugAndPlayDevices),
# unless a Root\Q2QSPEN device already exists (then only the driver is updated). Persistent by design (the driver is meant to
# stay); removal: pnputil /remove-device <id> and pnputil /delete-driver <oem>.inf /uninstall.
# Records the device state, its Device Parameters (Q2qSpenState / Q2qSpenQuery / Q2qSpenPackets) and the HID pen collection.
param([string]$OutDir = (Join-Path $PSScriptRoot 'out'), [string]$Package = (Join-Path $PSScriptRoot 'q2qspen'))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $OutDir | Out-Null
$log = Join-Path $OutDir 'spen-install.txt'
function Note($t) { [System.IO.File]::AppendAllText($log, ((Get-Date -Format o) + ' up ' + [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) + ' ' + $t + "`r`n")) }
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Q2qRootDev {
    [StructLayout(LayoutKind.Sequential)] public struct SP_DEVINFO_DATA { public int cbSize; public Guid ClassGuid; public int DevInst; public IntPtr Reserved; }
    [DllImport("setupapi.dll", SetLastError = true)] static extern IntPtr SetupDiCreateDeviceInfoList(ref Guid cls, IntPtr hwnd);
    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool SetupDiCreateDeviceInfoW(IntPtr set, string name, ref Guid cls, string desc, IntPtr hwnd, int flags, ref SP_DEVINFO_DATA d);
    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool SetupDiSetDeviceRegistryPropertyW(IntPtr set, ref SP_DEVINFO_DATA d, int prop, byte[] buf, int size);
    [DllImport("setupapi.dll", SetLastError = true)] static extern bool SetupDiCallClassInstaller(int fn, IntPtr set, ref SP_DEVINFO_DATA d);
    [DllImport("setupapi.dll", SetLastError = true)] static extern bool SetupDiDestroyDeviceInfoList(IntPtr set);
    [DllImport("newdev.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool UpdateDriverForPlugAndPlayDevicesW(IntPtr hwnd, string hwid, string inf, int flags, out bool reboot);
    public static string Create(string hwid, string inf) {
        Guid hid = new Guid("745A17A0-74D3-11D0-B6FE-00A0C90F57DA");
        IntPtr set = SetupDiCreateDeviceInfoList(ref hid, IntPtr.Zero);
        if (set == new IntPtr(-1)) return "list error " + Marshal.GetLastWin32Error();
        try {
            SP_DEVINFO_DATA d = new SP_DEVINFO_DATA(); d.cbSize = Marshal.SizeOf(d);
            if (!SetupDiCreateDeviceInfoW(set, "HIDClass", ref hid, "q2q S Pen", IntPtr.Zero, 1, ref d)) return "create error " + Marshal.GetLastWin32Error();
            byte[] ids = System.Text.Encoding.Unicode.GetBytes(hwid + "\0\0");
            if (!SetupDiSetDeviceRegistryPropertyW(set, ref d, 1, ids, ids.Length)) return "hwid error " + Marshal.GetLastWin32Error();
            if (!SetupDiCallClassInstaller(0x19, set, ref d)) return "register error " + Marshal.GetLastWin32Error();
        } finally { SetupDiDestroyDeviceInfoList(set); }
        return Update(hwid, inf);
    }
    public static string Update(string hwid, string inf) {
        bool reboot;
        if (!UpdateDriverForPlugAndPlayDevicesW(IntPtr.Zero, hwid, inf, 1, out reboot)) return "update error " + Marshal.GetLastWin32Error();
        return "ok reboot=" + reboot;
    }
}
'@
$inf = Join-Path $Package 'q2qspen.inf'
foreach ($f in 'q2qspen.inf', 'q2qspen.sys', 'q2qspen.cat') { Note ("file $f " + (Get-FileHash -LiteralPath (Join-Path $Package $f) -Algorithm SHA256).Hash) }
$existing = @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.HardwareID -contains 'Root\Q2QSPEN' })
if ($existing.Count -gt 0) {
    Note ('existing device(s): ' + (($existing | ForEach-Object { $_.InstanceId + '=' + $_.Status }) -join ' '))
    Note ('update: ' + [Q2qRootDev]::Update('Root\Q2QSPEN', $inf))
} else {
    Note ('create: ' + [Q2qRootDev]::Create('Root\Q2QSPEN', $inf))
}
Start-Sleep -Seconds 3
foreach ($d in @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.HardwareID -contains 'Root\Q2QSPEN' })) {
    $pc = $null; try { $pc = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_ProblemCode).Data } catch { }
    $drv = $null; try { $drv = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data } catch { }
    Note ("device $($d.InstanceId) status=$($d.Status) problem=$pc inf=$drv")
    $dp = "HKLM:\SYSTEM\CurrentControlSet\Enum\$($d.InstanceId)\Device Parameters"
    try {
        $p = Get-ItemProperty -LiteralPath $dp -ErrorAction Stop
        $st = [byte[]]$p.Q2qSpenState
        if ($st) { Note ('Q2qSpenState ' + ((0..3 | ForEach-Object { '{0:x8}' -f [BitConverter]::ToUInt32($st, $_ * 4) }) -join ' ')) }
        if ($p.Q2qSpenQuery) { Note ('Q2qSpenQuery ' + (([byte[]]$p.Q2qSpenQuery | ForEach-Object { $_.ToString('x2') }) -join '')) }
        Note ("Q2qSpenPackets $($p.Q2qSpenPackets) InvertX $($p.InvertX) InvertY $($p.InvertY) Swap $($p.Swap)")
    } catch { Note "device parameters unreadable: $_" }
}
foreach ($h in @(Get-PnpDevice -Class HIDClass -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'HID\*' -and $_.InstanceId -match 'Q2QSPEN|VID_1209&PID_0F36' })) { Note ("hid child $($h.InstanceId) $($h.FriendlyName) status=$($h.Status)") }
try { Note ('pen capability (SM_DIGITIZER 94) via user32 not available in services; PointerDevice list follows') } catch { }
Note 'end spen-install'
