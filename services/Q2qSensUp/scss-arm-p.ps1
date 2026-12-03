# q2q 2026-11-26 scss-arm-p = scss-arm-c of sns13-sns15 for the persistent sensors boot service; only change: step 1b (see there).
# q2q 2026-11-24 sns3 arming step (sensors ladder S3, FIRST REAL SLPI LOAD). PREPARED ON THE HOST, NOT RUN.
# Derived from build/q2q-slpi-rung7-20261123/scsb2-hook/scss-arm-b.ps1 (run as scsb1/scsb2). Differences, and nothing else:
#  * image = the Samsung SLPI (C:\Q2qSensors\fw\qcslpi8350.mbn, squash of NON-HLOS slpi.mdt, sha 50c9c5ba) instead of the BSP test image;
#  * PIL target = 0x9C700000 / 0x1600000 (DT pil_slpi_region, = the image span) instead of 0x88200000 / 0x1500000;
#  * extra guard: the boot must be the one-time BCD entry with the 0x9B800-0x9DCFF badmemorylist (S2), on top of the RAM-overlap guard.
# Prerequisites (S2, offline): PIL SubsystemLoad\SLPI MemoryAddress 0x9C700000 + MemoryReservation 0x1600000, BCD one-shot reservation.
# SCSS and Resources are VOLATILE; SCSSRestartEnabled is restored in finally. Expected best case: PAS_INIT/MEM_SETUP/AUTH 0 and SSC SMP2P ready.
param([string]$OutDir = (Join-Path $PSScriptRoot 'out'))
$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force $OutDir | Out-Null
$log = Join-Path $OutDir 'scss-arm-c.txt'
function Note($t) {
    $line = (Get-Date -Format o) + ' up ' + [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) + ' ' + $t + "`r`n"
    [System.IO.File]::AppendAllText($log, $line, [System.Text.Encoding]::UTF8)
}
function Stop-Guard($t) { Note "GUARD FAILED, nothing armed: $t"; exit 2 }

Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Q2qArmReg {
    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)]
    static extern int RegGetValueW(IntPtr key, string sub, string value, uint flags, out uint type, byte[] data, ref uint size);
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
    return "status=$($d.Status) problem=$c"
}

$targetBase = [uint64]0x9C700000L
$targetSize = [uint64]0x1600000L
$imageSha = '50C9C5BA685D2A455CD44323CE6213E25FE260A0FC9522DBC92900AFBA465C41'
# sns13: RSCS-l2all.bin (L2 on in PSTATE 0, 1 and 2); sns12: the SCSS PEP file is the store RSCS.bin (a8f15b3d) + the pm8350c L2 vote (scripts/build_q2q_rscs_l2.py), staged by the host
$rscsSha = 'F88AA6D85F9ECEA0CE2FE145575230ED8F8E0A011F2D259D8E7FAB2A19893FBC'
$image = "$env:SystemDrive\Q2qSensors\fw\qcslpi8350.mbn"   # port: no fixed drive letter
$rscs = "$env:SystemDrive\Q2qSensors\cfg\RSCS-l2all.bin"
Note 'start scss-arm-c'

# 1. Exact device: the _SUB-less SCSS node, failed with problem 31, no leftover configuration.
$enum = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey('SYSTEM\CurrentControlSet\Enum\ACPI\QCOM1A1F')
if (-not $enum) { Stop-Guard 'no ACPI\QCOM1A1F node' }
$inst = @($enum.GetSubKeyNames())
if ($inst.Count -ne 1) { Stop-Guard "instances=$($inst.Count)" }
$id = "ACPI\QCOM1A1F\$($inst[0])"
$instKey = "SYSTEM\CurrentControlSet\Enum\$id"
$hw = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey($instKey)
if (@($hw.GetValue('HardwareID')) -match 'SUBSYS_') { Stop-Guard 'node has a SUBSYS id' }
if ($hw.GetValue('Service') -ne 'qcsubsys') { Stop-Guard 'service is not qcsubsys' }
$before = Get-Status $id
Note "device $id $before"
if ($before -notmatch 'problem=31$') { Stop-Guard "unexpected state $before" }
$driver = $hw.GetValue('Driver')
if (-not $driver) { Stop-Guard 'no driver key' }
$driverPath = "SYSTEM\CurrentControlSet\Control\Class\$driver"
$devPath = "$instKey\Device Parameters"
$hklm = [Microsoft.Win32.Registry]::LocalMachine
if ($hklm.OpenSubKey("$driverPath\SCSS")) { Stop-Guard 'SCSS key already exists' }
if ($hklm.OpenSubKey("$devPath\Resources")) { Stop-Guard 'Resources key already exists' }

# 1b. (persistent copy, 2026-11-26) the one-time BCD entry text check of the trials is replaced by the RAM checks: the reservation is
# now the persistent badmemorylist of {default}; rhmguard.ps1 (run before this script by q2qsensup) and step 4 below prove for THIS
# boot that the SLPI window and the ARPC RHM heaps hold no Windows RAM, which is what the text check stood for.
$cur = (& bcdedit.exe /enum '{current}' 2>&1 | Out-String)
Note ('bcd current: ' + (($cur -split "`r?`n" | Where-Object { $_ -match '^(description|badmemorylist)' }) -join ' ; '))

# 2. Exact files, never modified (Samsung image staged by the host; RSCS.bin from the store).
foreach ($pair in @(@($image, $imageSha), @($rscs, $rscsSha))) {
    if (-not (Test-Path -LiteralPath $pair[0])) { Stop-Guard "missing $($pair[0])" }
    $h = (Get-FileHash -LiteralPath $pair[0] -Algorithm SHA256).Hash
    Note "file $($pair[0]) $h"
    if ($h -ne $pair[1]) { Stop-Guard "hash mismatch $($pair[0])" }
}

# 3. Exact PIL values for this trial.
$pilEnum = $hklm.OpenSubKey('SYSTEM\CurrentControlSet\Enum\ACPI\QCOM1AE0')
if (-not $pilEnum -or @($pilEnum.GetSubKeyNames()).Count -ne 1) { Stop-Guard 'PIL node not unique' }
$pil = $hklm.OpenSubKey("SYSTEM\CurrentControlSet\Enum\ACPI\QCOM1AE0\$(@($pilEnum.GetSubKeyNames())[0])\Device Parameters\SubsystemLoad\SLPI")
if (-not $pil) { Stop-Guard 'no PIL SLPI key' }
[uint32]$addr = [BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$pil.GetValue('MemoryAddress')), 0)
[uint32]$size = [BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$pil.GetValue('MemoryReservation')), 0)
Note ('PIL SLPI address 0x{0:x} reservation 0x{1:x}' -f $addr, $size)
if ([uint64]$addr -ne $targetBase -or [uint64]$size -ne $targetSize) { Stop-Guard 'PIL values differ from the trial' }

# 4. The target range must contain no Windows RAM in THIS boot.
$raw = [Q2qArmReg]::Read('HARDWARE\RESOURCEMAP\System Resources\Physical Memory', '.Translated')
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

# 5. Arm: volatile configuration, restart disabled for SCSS only, one device restart, bounded sampling, cleanup.
$params = 'SYSTEM\CurrentControlSet\Services\qcsubsys\Parameters'
$oldRestart = $hklm.OpenSubKey($params).GetValue('SCSSRestartEnabled')
try {
    $parent = $hklm.OpenSubKey($driverPath, $true)
    $k = $parent.CreateSubKey('SCSS', [Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree, [Microsoft.Win32.RegistryOptions]::Volatile)
    $k.SetValue('ImagePath', $image, [Microsoft.Win32.RegistryValueKind]::String)
    $k.SetValue('RPEC', [string[]]@('{2c17a886-fe66-4e10-a6ec-9e9ea942eb24}'), [Microsoft.Win32.RegistryValueKind]::MultiString)
    $k.SetValue('Interfaces', [string[]]@('{E2EB84C1-4068-4994-A48F-F3AC0D38DC29}', '{E022FF1A-C06C-42D8-94FE-90D876FC0B75}', '{F9D15453-8335-434c-AA72-FCD925F135F3}'), [Microsoft.Win32.RegistryValueKind]::MultiString)
    $k.SetValue('IgnoreWdogEnabled', 1, [Microsoft.Win32.RegistryValueKind]::DWord)
    $k.SetValue('UefiLoadedSubsysDetectionStatus', 1, [Microsoft.Win32.RegistryValueKind]::DWord)
    $k.Close()
    $devParent = $hklm.OpenSubKey($devPath, $true)
    $r2 = $devParent.CreateSubKey('Resources', [Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree, [Microsoft.Win32.RegistryOptions]::Volatile)
    $r2.SetValue('BinaryPath', $rscs, [Microsoft.Win32.RegistryValueKind]::String)
    $r2.Close()
    $svc = $hklm.OpenSubKey($params, $true)
    $svc.SetValue('SCSSRestartEnabled', 0, [Microsoft.Win32.RegistryValueKind]::DWord)
    $svc.Close()
    Note 'armed: volatile SCSS and Resources written, SCSSRestartEnabled=0; restarting device'
    $p = Start-Process -FilePath "$env:windir\System32\pnputil.exe" -ArgumentList @('/restart-device', "`"$id`"") -PassThru -WindowStyle Hidden
    if ($p.WaitForExit(30000)) { Note "pnputil exit $($p.ExitCode)" } else { Note 'pnputil still running after 30 s' }
    $t0 = [Diagnostics.Stopwatch]::StartNew()
    foreach ($mark in 5, 15, 30) {
        while ($t0.Elapsed.TotalSeconds -lt $mark) { Start-Sleep -Milliseconds 500 }
        Note "sample +$mark s $(Get-Status $id)"
    }
} finally {
    try {
        if ($null -ne $oldRestart) {
            $svc = $hklm.OpenSubKey($params, $true)
            $svc.SetValue('SCSSRestartEnabled', $oldRestart, [Microsoft.Win32.RegistryValueKind]::DWord)
            $svc.Close()
        } else {
            $svc = $hklm.OpenSubKey($params, $true)
            $svc.DeleteValue('SCSSRestartEnabled', $false)
            $svc.Close()
        }
        $hklm.OpenSubKey($driverPath, $true).DeleteSubKeyTree('SCSS', $false)
        $hklm.OpenSubKey($devPath, $true).DeleteSubKeyTree('Resources', $false)
        Note 'cleanup: SCSSRestartEnabled restored, volatile keys removed'
    } catch { Note "cleanup error: $_" }
}
Note 'end scss-arm-c'
exit 0

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCAtJy94siJS8Hxi
# LBZngEuHyhFIAwmrTf1YjxcV+KiHaaCCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
# rUbzsct30wuEMA0GCSqGSIb3DQEBCwUAMDExLzAtBgNVBAMMJlEycVNpZ25pbmdQ
# cm9iZS0yMDI2MTAxM1QxNzM3NDkwMDIzOTFaMB4XDTI2MTAxMjE0MzAwMloXDTI3
# MTAxMzE1NDE1MVowMTEvMC0GA1UEAwwmUTJxU2lnbmluZ1Byb2JlLTIwMjYxMDEz
# VDE3Mzc0OTAwMjM5MVowggGiMA0GCSqGSIb3DQEBAQUAA4IBjwAwggGKAoIBgQCr
# I/u++AN185IJmPUiUBYvfxxGmOcTDEGIUjmWUZ41U1H6GEVjL88wjTXvlF93jbLr
# CsOfTBM4l2BWtcMn1Up08nFdXtPdzrvRF1RZ4yiszzK9DAU8yrCCvFxoXVzSJvHx
# 3TfWSmZ5OyBRwnVVI9U9tN3XQYJDPqQsZuMMgBqWzwgkfo5DV6X4Y/WmAUD42kmR
# NrPoUm8hnigTN8W5D8IHkLd4SeupaWpA/BTQCmlDsb4wYR4atJl1JMhQXwQqxNEo
# uQtvC0t+e5YrNyr8aSQL8+ixNOxPW8iUNxobdKsYoNyglLU8/+LiABKjWvS+9f2U
# 8hje8nMu2LnCkb9YyLGe6ABUk9iE0caRyuRTw5hzZkG7L1+8csNM+1mOgOONRyQa
# W/Ojjp/m3p33FrstcLDB9pPAWIdtpIceeq1CWv9e4TYE2zDkZItBsJNh3x1qHdsc
# y8H6vofWodFTfPl4NOWC1VqxQJFDfk1KqeZ5p9yPDvVWblfXFr73GHnshWB3K3UC
# AwEAAaNGMEQwDgYDVR0PAQH/BAQDAgeAMBMGA1UdJQQMMAoGCCsGAQUFBwMDMB0G
# A1UdDgQWBBSDFgPuBKblTWhZLc1f0Bvk4WCHMDANBgkqhkiG9w0BAQsFAAOCAYEA
# jFXLHhxakyRr/z0a4/6stcjAelk7WPwZZpamDZF90ItiIThqm3MHtnxO54FAdrXb
# TDjYN2ZhV9Omc5UZtdDqUc4xgIIWcStYhW0rcSIkkwgaLhlVeTIp0rVOsBITelcy
# eK44CN2tS9p74jSpDxL9FVbXPizKXA9wEd0c84pnMOxqDA295mY90AqwWLF75Dvj
# x+zlxwJbnbVJiXuIhRn4xsLiHS6OAafmRk116JmlmD4YKLj5vFAcu3v8lH6a+Yby
# S8Ur2DpJu6P+mzPCB/YxiQCx4/VdYMGbiqQqlQRyiZrOvMgsvacuWEKw94F/VvWb
# 8H1asAUHzNed4B0FGzbqa13mic6Fl1EVhODWOX/EhKPHIL5Z5l4kv0PqjGH4K5ZY
# bMP8e8+v2uTdBm7fentD8aT35JX3RqOCRUIl3PxUGtV2wxsha7jglkAQjfgbQrzG
# 09E5kdjBVm6RMYmbjmsuCdf67fCKFYnRAvIL0fOZw+XCL7v4UBm+Y0MxRmjLNqIC
# MYICdzCCAnMCAQEwRTAxMS8wLQYDVQQDDCZRMnFTaWduaW5nUHJvYmUtMjAyNjEw
# MTNUMTczNzQ5MDAyMzkxWgIQF6pvE2l13q1G87HLd9MLhDANBglghkgBZQMEAgEF
# AKCBhDAYBgorBgEEAYI3AgEMMQowCKACgAChAoAAMBkGCSqGSIb3DQEJAzEMBgor
# BgEEAYI3AgEEMBwGCisGAQQBgjcCAQsxDjAMBgorBgEEAYI3AgEVMC8GCSqGSIb3
# DQEJBDEiBCCbpkRZkIUwPQzgtMIY87DPeJtKc+uLE1TMjLMY55gWezANBgkqhkiG
# 9w0BAQEFAASCAYBKm1eGLBzPAnKigwf6/nulKeXKfQrc9kJV7Up7+4mtEbZf8lam
# p+jyvAOGt9HQLwy7KsogJMeJ8+sYtSdl2zIacK1a4mV/qj+Qvhus+P4a1tnUdqKX
# bqymtFCQ2hq0wU86xX7tDvYl/AH60qO9+eLg5OjEALtJemE5oEZvyOwccrLzjRn7
# iSUSBiT4QwS/BKaM5egK952OggqD2kpfyxPP2OlAtTjXhamSLVXwfRml8dSzCbQ8
# O8IBLY60cWOqtBts3zu7io83RAc8yp7RXcMg+HN78WJzBlv6mJkYqsJRwrrpji65
# bs2CfW5BdHq3mRb9PjeJJN4lA4xdGaG5PKiajAXdqhOUY01IKZxjx04oS15kdD6d
# S/832Wg1mtb4wCx4sLiNhGrAzrPJYN1UgYn1JCcSZrh9FRxVldJz0DCR/h2GJUA5
# Z0qe80GrPs3Kfsfn1kQxvW7HhA8lJDBoapyUc6VY1wDHKWhz8MgQ0f84H+iUrpML
# Kqf8TERw35jt3fQ=
# SIG # End signature block
