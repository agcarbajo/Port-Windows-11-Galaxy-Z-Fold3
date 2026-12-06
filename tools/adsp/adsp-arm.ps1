# q2q 2026-12-06 adsp-arm (microphone front, audio plan step B, trial ad1): FIRST LOAD of the Samsung ADSP under Windows.
# Derived from build/q2q-sens-persist-20261126/service/scss-arm-p.ps1 (the proven SLPI path: _SUB-less node failed with problem 31,
# volatile subsystem key + volatile Resources, restart disabled for that subsystem only, one device restart, bounded sampling, cleanup).
# Differences, and nothing else:
#  * node ACPI\QCOM1A1B (\_SB.ADSP of SSDT Q2QADSP), subsystem key ADSP, restart switch ADSPRestartEnabled;
#  * image = the Samsung ADSP (squash of NON-HLOS adsp.mdt + b00..b25, sha 134e8064, ELF32 relocatable, span 0x3000000), copied
#    in this hook folder (no persistent file elsewhere);
#  * PIL target = 0x85200000 / 0x3000000 (phone DT qcom,lpass@17300000 memory-region, no-map) instead of the MTP 0x86100000 / 0x2100000;
#  * subsystem values = the BSP qcsubsys_ext_adsp8350.inf [SUBSYSReg] for ADSP, except ImagePath (Samsung image) and
#    UefiLoadedSubsysDetectionStatus 1 (skip the UEFI-loaded check: this UEFI never loads the ADSP; the SCSS extension sets 1 too);
#  * Resources\BinaryPath = RADS.bin of that extension (BSP copy in the hook folder; the phone's store folder has none, ad1) (decoded 2026-12-06: \_SB.ADSP PSTATE 0 = rails cx/mx/lpicx/lpimx/xo +
#    LPASS bus votes, i.e. the DT proxy votes; nothing board specific).
# Prerequisites (offline, before the boot): PIL SubsystemLoad\ADSP MemoryAddress 0x85200000 + MemoryReservation 0x3000000.
param([string]$OutDir = (Join-Path $PSScriptRoot 'out'))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $OutDir | Out-Null
$log = Join-Path $OutDir 'adsp-arm.txt'
function Note($t) {
    $line = (Get-Date -Format o) + ' up ' + [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) + ' ' + $t + "`r`n"
    [System.IO.File]::AppendAllText($log, $line, [System.Text.Encoding]::UTF8)
}
function Stop-Guard($t) { Note "GUARD FAILED, nothing armed: $t"; exit 2 }

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Q2qAdspReg {
    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)]
    static extern int RegGetValueW(IntPtr key, string sub, string value, uint flags, out uint type, byte[] data, ref uint size);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode)]
    public static extern uint QueryDosDevice(string name, System.Text.StringBuilder target, int max);
    public static byte[] Read(string sub, string value) {
        IntPtr hklm = new IntPtr(unchecked((int)0x80000002));
        uint type, size = 0;
        if (RegGetValueW(hklm, sub, value, 0xFFFF, out type, null, ref size) != 0 || size == 0) return null;
        byte[] data = new byte[size];
        if (RegGetValueW(hklm, sub, value, 0xFFFF, out type, data, ref size) != 0) return null;
        Array.Resize(ref data, (int)size);
        return data;
    }
}
'@

function Read-Runs([byte[]]$b) {
    $runs = New-Object System.Collections.ArrayList
    $p = 4
    for ($f = 0; $f -lt [BitConverter]::ToUInt32($b, 0); $f++) {
        $n = [BitConverter]::ToUInt32($b, $p + 12)
        $p += 16
        for ($i = 0; $i -lt $n; $i++) {
            $type = $b[$p]
            $flags = [BitConverter]::ToUInt16($b, $p + 2)
            if ($type -eq 3 -or $type -eq 7) {
                [uint64]$len = [BitConverter]::ToUInt32($b, $p + 12)
                if ($flags -band 0x200) { $len = $len -shl 8 } elseif ($flags -band 0x400) { $len = $len -shl 16 } elseif ($flags -band 0x800) { $len = $len -shl 32 }
                [uint64]$start = [BitConverter]::ToUInt64($b, $p + 4)
                [void]$runs.Add([pscustomobject]@{ Start = $start; End = $start + $len })
            }
            $p += 20
        }
    }
    return ,$runs
}
function Get-Status($id) {
    $d = Get-PnpDevice -InstanceId $id
    $c = (Get-PnpDeviceProperty -InstanceId $id -KeyName DEVPKEY_Device_ProblemCode).Data
    $s = $null
    try { $s = '0x{0:x8}' -f [uint32](Get-PnpDeviceProperty -InstanceId $id -KeyName DEVPKEY_Device_ProblemStatus).Data } catch { $s = '-' }
    $b = New-Object System.Text.StringBuilder 512
    $dd = if ([Q2qAdspReg]::QueryDosDevice('SUBSYS_ADSP', $b, 512) -gt 0) { 'SUBSYS_ADSP=' + $b.ToString() } else { 'SUBSYS_ADSP absent' }
    return "status=$($d.Status) problem=$c pstatus=$s $dd"
}

$targetBase = [uint64]0x85200000L
$targetSize = [uint64]0x3000000L
$storeName = 'qcsubsys_ext_adsp8350.inf_arm64_e57aec8395c4fd93'
$imageSha = '134E8064C19345F1C6CAA6B44E25A37223811EDD097DEC590BA84BBFFB5BFDFF'
$radsSha = '978E4812FE4625158657F345F2688BA39382B689783981E0636563C486026088'
$store = Join-Path $env:windir "System32\DriverStore\FileRepository\$storeName"
$image = Join-Path $PSScriptRoot 'qcadsp8350.mbn'
$rads = Join-Path $PSScriptRoot 'RADS.bin'   # ad2: the installed extension folder holds no RADS.bin (ad1 guard); the BSP copy 978e4812 rides in the hook folder
Note 'start adsp-arm'

# 1. Exact device: the _SUB-less ADSP node, failed with problem 31, no leftover configuration.
$enum = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey('SYSTEM\CurrentControlSet\Enum\ACPI\QCOM1A1B')
if (-not $enum) { Stop-Guard 'no ACPI\QCOM1A1B node' }
$inst = @($enum.GetSubKeyNames())
if ($inst.Count -ne 1) { Stop-Guard "instances=$($inst.Count)" }
$id = "ACPI\QCOM1A1B\$($inst[0])"
$instKey = "SYSTEM\CurrentControlSet\Enum\$id"
$hw = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($instKey)
if (@($hw.GetValue('HardwareID')) -match 'SUBSYS_') { Stop-Guard 'node has a SUBSYS id' }
if ($hw.GetValue('Service') -ne 'qcsubsys') { Stop-Guard ('service is not qcsubsys: ' + $hw.GetValue('Service')) }
$before = Get-Status $id
Note "device $id $before"
if ($before -notmatch 'problem=31 ') { Stop-Guard "unexpected state $before" }
$driver = $hw.GetValue('Driver')
if (-not $driver) { Stop-Guard 'no driver key' }
$driverPath = "SYSTEM\CurrentControlSet\Control\Class\$driver"
$devPath = "$instKey\Device Parameters"
$hklm = [Microsoft.Win32.Registry]::LocalMachine
if ($hklm.OpenSubKey("$driverPath\ADSP")) { Stop-Guard 'ADSP key already exists' }
if ($hklm.OpenSubKey("$devPath\Resources")) { Stop-Guard 'Resources key already exists' }
Note ('driver key ' + $driver + ' | HW key values: ' + ((@($hklm.OpenSubKey($devPath).GetSubKeyNames())) -join ','))

# 2. Exact files, never modified (Samsung image in this hook folder; RADS.bin from the store).
foreach ($pair in @(@($image, $imageSha), @($rads, $radsSha))) {
    if (-not (Test-Path -LiteralPath $pair[0])) { Stop-Guard "missing $($pair[0])" }
    $h = (Get-FileHash -LiteralPath $pair[0] -Algorithm SHA256).Hash
    Note "file $($pair[0]) $h"
    if ($h -ne $pair[1]) { Stop-Guard "hash mismatch $($pair[0])" }
}

# 3. Exact PIL values for this trial.
$pilEnum = $hklm.OpenSubKey('SYSTEM\CurrentControlSet\Enum\ACPI\QCOM1AE0')
if (-not $pilEnum -or @($pilEnum.GetSubKeyNames()).Count -ne 1) { Stop-Guard 'PIL node not unique' }
$pil = $hklm.OpenSubKey("SYSTEM\CurrentControlSet\Enum\ACPI\QCOM1AE0\$(@($pilEnum.GetSubKeyNames())[0])\Device Parameters\SubsystemLoad\ADSP")
if (-not $pil) { Stop-Guard 'no PIL ADSP key' }
[uint32]$addr = [BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$pil.GetValue('MemoryAddress')), 0)
[uint32]$size = [BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$pil.GetValue('MemoryReservation')), 0)
Note ('PIL ADSP address 0x{0:x} reservation 0x{1:x}' -f $addr, $size)
if ([uint64]$addr -ne $targetBase -or [uint64]$size -ne $targetSize) { Stop-Guard 'PIL values differ from the trial' }

# 4. The target range must contain no Windows RAM in THIS boot.
$raw = [Q2qAdspReg]::Read('HARDWARE\RESOURCEMAP\System Resources\Physical Memory', '.Translated')
if ($null -eq $raw -or $raw.Length -lt 24) { Stop-Guard 'physical memory map unreadable' }
$runs = Read-Runs $raw
if ($runs.Count -lt 1) { Stop-Guard 'physical memory map empty' }
[uint64]$overlap = 0
foreach ($r in $runs) {
    $a = [math]::Max([decimal]$r.Start, [decimal]$targetBase)
    $b = [math]::Min([decimal]$r.End, [decimal]($targetBase + $targetSize))
    if ($b -gt $a) { $overlap += [uint64]($b - $a) }
}
Note ('RAM overlap of target 0x{0:x}+0x{1:x} = 0x{2:x} in {3} runs' -f $targetBase, $targetSize, $overlap, $runs.Count)
if ($overlap -ne 0) { Stop-Guard 'target range is Windows RAM' }

# 5. Arm: volatile configuration, restart disabled for ADSP only, one device restart, bounded sampling, cleanup.
$params = 'SYSTEM\CurrentControlSet\Services\qcsubsys\Parameters'
$oldRestart = $hklm.OpenSubKey($params).GetValue('ADSPRestartEnabled')
try {
    $parent = $hklm.OpenSubKey($driverPath, $true)
    $k = $parent.CreateSubKey('ADSP', [Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree, [Microsoft.Win32.RegistryOptions]::Volatile)
    $k.SetValue('ImagePath', $image, [Microsoft.Win32.RegistryValueKind]::String)
    $k.SetValue('RPEC', [string[]]@('{99CA9C16-4E1E-4970-B49E-2CA56753588B}'), [Microsoft.Win32.RegistryValueKind]::MultiString)
    $k.SetValue('Interfaces', [string[]]@('{E2EB84C1-4068-4994-A48F-F3AC0D38DC29}', '{E022FF1A-C06C-42D8-94FE-90D876FC0B75}', '{F9D15453-8335-434c-AA72-FCD925F135F3}'), [Microsoft.Win32.RegistryValueKind]::MultiString)
    $k.SetValue('MANU', 0x06be0baf, [Microsoft.Win32.RegistryValueKind]::DWord)
    $k.SetValue('IgnoreWdogEnabled', 1, [Microsoft.Win32.RegistryValueKind]::DWord)
    $k.SetValue('SubsysUefiLoadedImageAction', 2, [Microsoft.Win32.RegistryValueKind]::DWord)
    $k.SetValue('UefiLoadedImageTZProcID', 0x1F, [Microsoft.Win32.RegistryValueKind]::DWord)
    $k.SetValue('UefiLoadedSubsysDetectionStatus', 1, [Microsoft.Win32.RegistryValueKind]::DWord)
    $k.SetValue('SpuAriFuseWorkAroundEnabled', 1, [Microsoft.Win32.RegistryValueKind]::DWord)
    $k.Close()
    $devParent = $hklm.OpenSubKey($devPath, $true)
    $r2 = $devParent.CreateSubKey('Resources', [Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree, [Microsoft.Win32.RegistryOptions]::Volatile)
    $r2.SetValue('BinaryPath', $rads, [Microsoft.Win32.RegistryValueKind]::String)
    $r2.Close()
    $svc = $hklm.OpenSubKey($params, $true)
    $svc.SetValue('ADSPRestartEnabled', 0, [Microsoft.Win32.RegistryValueKind]::DWord)
    $svc.Close()
    Note 'armed: volatile ADSP and Resources written, ADSPRestartEnabled=0; restarting device'
    $p = Start-Process -FilePath "$env:windir\System32\pnputil.exe" -ArgumentList @('/restart-device', "`"$id`"") -PassThru -WindowStyle Hidden
    if ($p.WaitForExit(60000)) { Note "pnputil exit $($p.ExitCode)" } else { Note 'pnputil still running after 60 s' }
    $t0 = [Diagnostics.Stopwatch]::StartNew()
    foreach ($mark in 5, 15, 30, 60) {
        while ($t0.Elapsed.TotalSeconds -lt $mark) { Start-Sleep -Milliseconds 500 }
        Note "sample +$mark s $(Get-Status $id)"
    }
} finally {
    try {
        $svc = $hklm.OpenSubKey($params, $true)
        if ($null -ne $oldRestart) { $svc.SetValue('ADSPRestartEnabled', $oldRestart, [Microsoft.Win32.RegistryValueKind]::DWord) } else { $svc.DeleteValue('ADSPRestartEnabled', $false) }
        $svc.Close()
        $hklm.OpenSubKey($driverPath, $true).DeleteSubKeyTree('ADSP', $false)
        $hklm.OpenSubKey($devPath, $true).DeleteSubKeyTree('Resources', $false)
        Note 'cleanup: ADSPRestartEnabled restored, volatile keys removed'
    } catch { Note "cleanup error: $_" }
}
Note 'end adsp-arm'
exit 0
