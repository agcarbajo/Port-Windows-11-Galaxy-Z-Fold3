# q2q 2026-11-26 sns14 child: THE VARIABLE of sns14 = the SSC subsensor_vdd rail on before the SLPI load. Starts the one-shot driver
# q2qsubl9.sys (pinned hash; bit-banged gpio76/77, s2mpb02 sub 0x59: chip 0x1D == 0x90, L9 CTRL 0x26 0x30 -> 0xB0, read back, left on,
# pads restored) once, records its result pairs, deletes the service. Writes subl9out\done.txt only when the rail is on (result 0 or 8).
$ErrorActionPreference = 'Continue'
$out = Join-Path $PSScriptRoot 'subl9out'
if (Test-Path "$out\done.txt") { exit 0 }
New-Item -ItemType Directory -Force $out | Out-Null
function Note($t) {
    $line = (Get-Date -Format o) + ' up ' + [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) + ' ' + $t + "`r`n"
    $fs = [System.IO.File]::Open("$out\run.txt", 'Append', 'Write', 'Read')
    $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close()
}
$hklm = [Microsoft.Win32.Registry]::LocalMachine
$sys = Join-Path $PSScriptRoot 'q2qsubl9.sys'
$h = (Get-FileHash -LiteralPath $sys -Algorithm SHA256).Hash
Note "start subl9, driver $h"
if ($h -ne '3DF02D515F7D355328C06128CED9B567F6780301FC117DB65CC720E461A18FAF') { Note 'GATE driver hash: not loaded'; exit 0 }
# 2026-11-28 subl9fix: a restart while this child runs (after sc create, before sc delete) leaves the demand-start service key behind,
# and the old gate then stopped every later boot here with the rail off (switcharm P2 boot C, 2026-11-27: key written 1.3 s after its
# shutdown /r; from P2 boot D on the SLPI fell at +5..+15 s). This script is the only user of the name, q2qsensup runs it once per boot
# and the driver is demand-start, so a key found now comes from an earlier boot: when the driver is stopped, delete the key and go on.
$svc = 'SYSTEM\CurrentControlSet\Services\Q2qSubL9'
$k0 = $hklm.OpenSubKey($svc)
if ($k0) {
    $k0.Close()
    $q = (& sc.exe query Q2qSubL9 2>&1 | Out-String) -replace '\s+', ' '
    if ($q -notmatch '\b1 STOPPED\b') { Note "GATE Q2qSubL9 key already exists and the driver is not stopped ($q): not loaded"; exit 0 }
    $d = (& sc.exe delete Q2qSubL9 2>&1 | Out-String) -replace '\s+', ' '
    $gone = $false
    for ($i = 0; $i -lt 10 -and -not $gone; $i++) { $k0 = $hklm.OpenSubKey($svc); if ($k0) { $k0.Close(); Start-Sleep -Milliseconds 200 } else { $gone = $true } }
    if (-not $gone) { Note "GATE stale Q2qSubL9 key still present after sc delete ($d): not loaded"; exit 0 }
    Note "stale Q2qSubL9 key of an earlier boot deleted (driver stopped; $d)"
}
$null = & sc.exe create Q2qSubL9 type= kernel start= demand error= ignore binPath= "$sys" 2>&1
$r = (& sc.exe start Q2qSubL9 2>&1 | Out-String) -replace '\s+', ' '
Note "sc start: $r"
$k = $hklm.OpenSubKey('SYSTEM\CurrentControlSet\Services\Q2qSubL9\Dump')
$res = -1
if ($k) {
    $b = [byte[]]$k.GetValue('Regs'); $n = [int]$k.GetValue('Count'); $k.Close()
    $txt = @(); for ($i = 0; $i -lt $n; $i++) { $id = [BitConverter]::ToUInt32($b, 8 * $i); $v = [BitConverter]::ToUInt32($b, 8 * $i + 4); $txt += ('{0:x2}={1:x}' -f $id, $v); if ($id -eq 1) { $res = $v } }
    Note ('pairs ' + ($txt -join ' ') + ' (01 result: 0 ok, 8 already on; 20 chip, 21 L9 before, 22 L9 after, 1x/5x pads before/after)')
} else { Note 'no Dump key' }
$null = & sc.exe stop Q2qSubL9 2>&1
$null = & sc.exe delete Q2qSubL9 2>&1
if ($res -eq 0 -or $res -eq 8) { Note "subsensor_vdd (s2mpb02 sub L9) ON, result $res"; Set-Content "$out\done.txt" 'done' } else { Note "subsensor_vdd NOT confirmed on, result $res" }

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCBuZNHxuwX8i9XU
# DrAXdRPi2aNhXESI2E4OchaWI5+Cf6CCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCCMaFPOiIJ9RFG6mS4N7DKMUWLgfhn2eHT8CL0SoaPZizANBgkqhkiG
# 9w0BAQEFAASCAYAHKEDabPlTYCJGNxJfxCx/99OFU46zqGqvte6h1C3kHlu02+jX
# WYf+xsjYQa0ylWpOuY3TeOD7Xnv/0J4Cc4uXnP67gVH8mfYWal+6RI5PHgkumTO7
# 4ffok2zSqbvIynrcIoPaYAggwNBh0rWskC5vZhTdC0n5rjb6oYKP01JoQgelyU3G
# iNgS3I84KCaWuPCsJbiG7KGCGfgLeeOBDTmiwW40aV74XUu7IRp62LtWTbNr0NbY
# iNdnC41rn2i0zvW3KczuGoGStVGIegcyEv5oKhaPOaOdmk6jU7R5tjYETGMAw26D
# 4eHBFR6EjUl/nMeQISt+j/PRknBVUhcE3XL/wknQdqbNuwObDwuEih4hKVcJV4Ku
# hy0fPbtPsm96gRtiD6JRrbqhtLTfO274wHnBFeKUJ7N3w2EL9RfeLB2ogIdq4c+m
# CMGyBZzoIvhs0hT3OEpe5f86895ZMydbR6gTTd3/ya7OVCeCppr1xnoLHP7b3zcE
# 9ehuWT9gEsztRaM=
# SIG # End signature block
