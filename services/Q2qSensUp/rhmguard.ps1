# q2q 2026-11-25 sns9 child (READ ONLY): safety gate before the SLPI load. With the Mappings\FASTRPC\Default fix qcSensors may start
# its FastRPC listener and the static sensors PD; qcadsprpc then hands the ARPC\RHM heaps 0x84A00000+0x200000 and 0x84C00000+0x600000
# to the DSP as they are (static audit). This boot must therefore be the one-time BCD entry whose badmemorylist also covers
# 0x84A00000-0x85200000 (q2q_bcd_badmemory.py set --extra-pfn 84A00:85200). Writes rhmout\done.txt only when the RAM overlap of
# that window in THIS boot is 0; otherwise the parent does not load the SLPI.
$ErrorActionPreference = 'Continue'
$out = Join-Path $PSScriptRoot 'rhmout'
New-Item -ItemType Directory -Force $out | Out-Null
function Note($t) {
    $line = (Get-Date -Format o) + ' up ' + [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) + ' ' + $t + "`r`n"
    $fs = [System.IO.File]::Open("$out\run.txt", 'Append', 'Write', 'Read')
    $bytes = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($bytes, 0, $bytes.Length); $fs.Flush($true); $fs.Close()
}
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Q2qRhmReg {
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
Note 'start rhmguard'
$cur = (& bcdedit.exe /enum '{current}' 2>&1 | Out-String)
$bml = @($cur -split "`r?`n" | Where-Object { $_ -match '^(description|badmemorylist)' })
Note ('bcd current: ' + ($bml -join ' ; '))
foreach ($k in @(Get-ChildItem 'HKLM:\SYSTEM\CurrentControlSet\Enum\ACPI\QCOM1A5C' -Recurse -ErrorAction SilentlyContinue | Where-Object { $_.Name -match '\\RHM$' })) {
    Note ('RHM key ' + $k.Name + ': ' + (($k.GetValueNames() | ForEach-Object { $_ + '=0x{0:x}' -f [uint32]([BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$k.GetValue($_)), 0)) }) -join ' '))
}
$raw = [Q2qRhmReg]::Read('HARDWARE\RESOURCEMAP\System Resources\Physical Memory', '.Translated')
if ($null -eq $raw -or $raw.Length -lt 24) { Note 'GATE physical memory map unreadable: no done'; exit 2 }
$runs = Read-Runs $raw
if ($runs.Count -lt 1) { Note 'GATE physical memory map empty: no done'; exit 2 }
$bad = $false
foreach ($w in @(@([uint64]0x84A00000L, [uint64]0x800000L), @([uint64]0x9C700000L, [uint64]0x1600000L))) {
    [uint64]$overlap = 0
    foreach ($r in $runs) {
        $lo = [math]::Max([decimal]$r.Start, [decimal]$w[0])
        $hi = [math]::Min([decimal]$r.End, [decimal]($w[0] + $w[1]))
        if ($hi -gt $lo) { $overlap += [uint64]($hi - $lo) }
    }
    Note ('RAM overlap of 0x{0:x}+0x{1:x} = 0x{2:x} in {3} runs' -f $w[0], $w[1], $overlap, $runs.Count)
    if ($overlap -ne 0) { $bad = $true }
}
if ($bad) { Note 'GATE a window is Windows RAM in this boot: no done (the parent skips the SLPI load)'; exit 2 }
Note 'end: both windows hold no Windows RAM'
Set-Content "$out\done.txt" 'done'

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCDwKbSZO5ZE2TVW
# Dm2A8ramhDVHPsqFX3T+yQ1QKL73U6CCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCDbUlCvbPxFMTLs68k3o9fkzz5OOJatxZDg24x77gHQKDANBgkqhkiG
# 9w0BAQEFAASCAYBpLUpv1/WbqWg7G7qMXYtfbq+DMfnasU4HZfbPsYxXmobwIKdN
# rySdAro3huIDoTdzdVVlbL6prrS3/oIKy1ze1BLpJvkwm6wpoi9AoRgQjCuTtQpK
# OJUk4h8ZYprLd/PK2VT2+AFnYMybE9N/OUZwRuzL4BtZhp1yaoyC4W8q69Yk62e7
# BWLyIW8MvPyOWGdjG/USGBDl/5Gbuc2mvmqFiAWJBdAfKRqPXIjIGORnwhgJwNGM
# bF+AZ/E7nErfHjxyVh1cbY4aJEypFxVlgpr6sGOmgRrHNKbzbHbbA5Ddnyaoc95c
# 399kVLYTXrBWYuGL2yJOxGDfzxzufF/cReXfifdhAQELCYz1FKVgPl9aHduTgdje
# M8pLaStiVnsaFrjURFCpZEbarTICxvO8iPvWr+KvGDYcRBUGfSeXc60MBassLmCX
# LV8q703C4bqfcsMSSV6/Rdv2yqdT+EwV62gmupZqHqT7V822o50AhqpueI8nqcgj
# vIEggNqnRIc5Mzo=
# SIG # End signature block
