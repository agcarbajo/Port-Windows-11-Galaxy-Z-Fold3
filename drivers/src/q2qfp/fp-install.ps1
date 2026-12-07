# q2q 2026-12-07 fp-install (fingerprint front, from spen-install.ps1): adds the signed q2qfp package (WBDI driver +
# WinBio adapter DLL) to the driver store and creates ONE root-enumerated device Root\Q2QFP for it (SetupDiCreateDeviceInfo + DIF_REGISTERDEVICE + UpdateDriverForPlugAndPlayDevices),
# unless a Root\Q2QFP device already exists (then only the driver is updated). Persistent by design (the driver is meant to
# stay); removal: pnputil /remove-device <id> and pnputil /delete-driver <oem>.inf /uninstall.
# Records the device state, its Device Parameters (Q2qFpState) and the WinBio service state.
param([string]$OutDir = (Join-Path $PSScriptRoot 'out'), [string]$Package = (Join-Path $PSScriptRoot 'q2qfp'))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $OutDir | Out-Null
$log = Join-Path $OutDir 'fp-install.txt'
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
        Guid hid = new Guid("53D29EF7-377C-4D14-864B-EB3A85769359");
        IntPtr set = SetupDiCreateDeviceInfoList(ref hid, IntPtr.Zero);
        if (set == new IntPtr(-1)) return "list error " + Marshal.GetLastWin32Error();
        try {
            SP_DEVINFO_DATA d = new SP_DEVINFO_DATA(); d.cbSize = Marshal.SizeOf(d);
            if (!SetupDiCreateDeviceInfoW(set, "Biometric", ref hid, "q2q fingerprint", IntPtr.Zero, 1, ref d)) return "create error " + Marshal.GetLastWin32Error();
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
$inf = Join-Path $Package 'q2qfp.inf'
foreach ($f in 'q2qfp.inf', 'q2qfp.sys', 'q2qfp.cat', 'q2qfpadapter.dll') { Note ("file $f " + (Get-FileHash -LiteralPath (Join-Path $Package $f) -Algorithm SHA256).Hash) }
$existing = @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.HardwareID -contains 'Root\Q2QFP' })
if ($existing.Count -gt 0) {
    Note ('existing device(s): ' + (($existing | ForEach-Object { $_.InstanceId + '=' + $_.Status }) -join ' '))
    Note ('update: ' + [Q2qRootDev]::Update('Root\Q2QFP', $inf))
} else {
    Note ('create: ' + [Q2qRootDev]::Create('Root\Q2QFP', $inf))
}
Start-Sleep -Seconds 3
foreach ($d in @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.HardwareID -contains 'Root\Q2QFP' })) {
    $pc = $null; try { $pc = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_ProblemCode).Data } catch { }
    $drv = $null; try { $drv = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data } catch { }
    Note ("device $($d.InstanceId) status=$($d.Status) problem=$pc inf=$drv")
    $dp = "HKLM:\SYSTEM\CurrentControlSet\Enum\$($d.InstanceId)\Device Parameters"
    try {
        $p = Get-ItemProperty -LiteralPath $dp -ErrorAction Stop
        $st = [byte[]]$p.Q2qFpState
        if ($st) { Note ('Q2qFpState ' + ((0..5 | ForEach-Object { '{0:x8}' -f [BitConverter]::ToUInt32($st, $_ * 4) }) -join ' ')) }
        foreach ($k in @(Get-ChildItem -LiteralPath "$dp\WinBio\Configurations" -Recurse -ErrorAction SilentlyContinue)) { Note ("winbio cfg $($k.PSChildName): " + (($k.Property | ForEach-Object { $_ + '=' + $k.GetValue($_) }) -join ' ')) }
    } catch { Note "device parameters unreadable: $_" }
}
Note ('adapter in WinBioPlugIns: ' + (Get-FileHash -LiteralPath "$env:windir\System32\WinBioPlugIns\q2qfpadapter.dll" -Algorithm SHA256 -ErrorAction SilentlyContinue).Hash)
$db = 'HKLM:\SYSTEM\CurrentControlSet\Services\WbioSrvc\Databases\{7A1A3C55-5E2E-4C4B-9E1F-2F0A8C3D9B21}'
if (Test-Path $db) { $v = Get-ItemProperty $db; Note ("database key: BiometricType=$($v.BiometricType) Attributes=$($v.Attributes) AutoCreate=$($v.AutoCreate) InitialSize=$($v.InitialSize)") } else { Note 'database key missing' }
try { Restart-Service WbioSrvc -Force -ErrorAction Stop; Note 'WbioSrvc restarted' } catch { Note ('WbioSrvc restart: ' + $_.Exception.Message) }
Start-Sleep -Seconds 3
Note ('WbioSrvc ' + (Get-Service WbioSrvc).Status)
Note 'end fp-install'
