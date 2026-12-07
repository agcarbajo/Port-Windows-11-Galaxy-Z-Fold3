# q2q 2026-12-07 mic-install (microphone front, endpoint bring-up): install / remove the q2qmic WaveRT capture miniport
# (build/q2q-mic-*/package, signed 67DBACED) as ONE root-enumerated device Root\Q2qMic. Same SetupAPI path as spen-install.ps1
# (SetupDiCreateDeviceInfo + DIF_REGISTERDEVICE + UpdateDriverForPlugAndPlayDevices), class MEDIA.
#   -Action install : refused if a Root\Q2qMic device already exists; records the device state and the KS/MMDevice view.
#   -Action remove  : pnputil /remove-device for every Root\Q2qMic device, /delete-driver of its oem inf (/uninstall /force),
#                     service q2qmic deleted, so the trial leaves nothing of the driver behind.
param([ValidateSet('install', 'remove')][string]$Action, [string]$OutDir = (Join-Path $PSScriptRoot 'out'), [string]$Package = $PSScriptRoot)
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $OutDir | Out-Null
$log = Join-Path $OutDir 'mic-install.txt'
function Note($t) { [System.IO.File]::AppendAllText($log, ((Get-Date -Format o) + ' up ' + [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) + ' ' + $t + "`r`n")) }
function MicDevs { @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.HardwareID -contains 'Root\Q2qMic' }) }
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Q2qMicDev {
    [StructLayout(LayoutKind.Sequential)] public struct SP_DEVINFO_DATA { public int cbSize; public Guid ClassGuid; public int DevInst; public IntPtr Reserved; }
    [DllImport("setupapi.dll", SetLastError = true)] static extern IntPtr SetupDiCreateDeviceInfoList(ref Guid cls, IntPtr hwnd);
    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool SetupDiCreateDeviceInfoW(IntPtr set, string name, ref Guid cls, string desc, IntPtr hwnd, int flags, ref SP_DEVINFO_DATA d);
    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool SetupDiSetDeviceRegistryPropertyW(IntPtr set, ref SP_DEVINFO_DATA d, int prop, byte[] buf, int size);
    [DllImport("setupapi.dll", SetLastError = true)] static extern bool SetupDiCallClassInstaller(int fn, IntPtr set, ref SP_DEVINFO_DATA d);
    [DllImport("setupapi.dll", SetLastError = true)] static extern bool SetupDiDestroyDeviceInfoList(IntPtr set);
    [DllImport("newdev.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool UpdateDriverForPlugAndPlayDevicesW(IntPtr hwnd, string hwid, string inf, int flags, out bool reboot);
    public static string Create(string hwid, string inf) {
        Guid media = new Guid("4d36e96c-e325-11ce-bfc1-08002be10318");
        IntPtr set = SetupDiCreateDeviceInfoList(ref media, IntPtr.Zero);
        if (set == new IntPtr(-1)) return "list error " + Marshal.GetLastWin32Error();
        try {
            SP_DEVINFO_DATA d = new SP_DEVINFO_DATA(); d.cbSize = Marshal.SizeOf(d);
            if (!SetupDiCreateDeviceInfoW(set, "MEDIA", ref media, "Galaxy Z Fold3 microphone (q2q)", IntPtr.Zero, 1, ref d)) return "create error " + Marshal.GetLastWin32Error();
            byte[] ids = System.Text.Encoding.Unicode.GetBytes(hwid + "\0\0");
            if (!SetupDiSetDeviceRegistryPropertyW(set, ref d, 1, ids, ids.Length)) return "hwid error " + Marshal.GetLastWin32Error();
            if (!SetupDiCallClassInstaller(0x19, set, ref d)) return "register error " + Marshal.GetLastWin32Error();
        } finally { SetupDiDestroyDeviceInfoList(set); }
        bool reboot;
        if (!UpdateDriverForPlugAndPlayDevicesW(IntPtr.Zero, hwid, inf, 1, out reboot)) return "update error " + Marshal.GetLastWin32Error();
        return "ok reboot=" + reboot;
    }
}
'@
function State($tag) {
    foreach ($d in MicDevs) {
        $pc = $null; try { $pc = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_ProblemCode).Data } catch { }
        $ps = '-'; try { $ps = '0x{0:x8}' -f [uint32](Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_ProblemStatus).Data } catch { }
        $drv = $null; try { $drv = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data } catch { }
        Note ("$tag device $($d.InstanceId) status=$($d.Status) problem=$pc pstatus=$ps inf=$drv")
    }
    foreach ($e in @(Get-PnpDevice -Class AudioEndpoint -ErrorAction SilentlyContinue)) { Note ("$tag endpoint $($e.InstanceId) status=$($e.Status) name=$($e.FriendlyName)") }
    $q = Get-CimInstance Win32_SystemDriver -Filter "Name='q2qmic'" -ErrorAction SilentlyContinue
    Note ("$tag service q2qmic " + $(if ($q) { $q.State + ' ' + $q.PathName } else { 'absent' }))
}
Note "start mic-install $Action"
if ($Action -eq 'install') {
    $inf = Join-Path $Package 'q2qmic.inf'
    foreach ($f in 'q2qmic.inf', 'q2qmic.sys', 'q2qmic.cat') { Note ("file $f " + (Get-FileHash -LiteralPath (Join-Path $Package $f) -Algorithm SHA256).Hash) }
    if ((MicDevs).Count -gt 0) { State 'GUARD existing'; Note 'GUARD FAILED: a Root\Q2qMic device already exists, nothing installed'; exit 2 }
    $t = [Diagnostics.Stopwatch]::StartNew()
    Note ('create: ' + [Q2qMicDev]::Create('Root\Q2qMic', $inf) + ' in ' + [math]::Round($t.Elapsed.TotalSeconds, 1) + ' s')
    Start-Sleep -Seconds 5
    State 'installed'
} else {
    foreach ($d in MicDevs) {
        $drv = $null; try { $drv = (Get-PnpDeviceProperty -InstanceId $d.InstanceId -KeyName DEVPKEY_Device_DriverInfPath).Data } catch { }
        Note ("remove-device $($d.InstanceId): " + ((& pnputil.exe /remove-device "$($d.InstanceId)" 2>&1 | Out-String) -replace '\s+', ' '))
        if ($drv -and $drv -like 'oem*.inf') { Note ("delete-driver ${drv}: " + ((& pnputil.exe /delete-driver $drv /uninstall /force 2>&1 | Out-String) -replace '\s+', ' ')) }
    }
    Note ('sc delete q2qmic: ' + ((& sc.exe delete q2qmic 2>&1 | Out-String) -replace '\s+', ' '))
    State 'removed'
}
Note "end mic-install $Action"
exit 0
