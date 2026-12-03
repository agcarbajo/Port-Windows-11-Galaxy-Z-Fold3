# q2qsensup (2026-11-26): persistent sensors bring-up for Windows on the Galaxy Z Fold3 (SM-F926B, q2q). Runs at every boot as SYSTEM
# (scheduled task q2q\SensUp, ONSTART) from C:\Windows\Q2qSensUp. It is the SLPI bring-up of the trials sns14/sns15, in the same order and
# with the same children (hashes pinned):
#   1. rhmguard.ps1   : the SLPI window 0x9C700000+0x1600000 and the ARPC RHM heaps 0x84A00000+0x800000 hold no Windows RAM in THIS boot
#                       (the persistent BCD badmemorylist of {default}); otherwise nothing is loaded.
#   2. subl9.ps1      : q2qsubl9.sys turns on the SSC subsensor_vdd rail (s2mpb02 sub LDO9 0x26 0x30 -> 0xB0).
#                       2026-11-28 subl9fix: only change = the pin of subl9.ps1 (bbbfb3b1, deletes a stale Q2qSubL9 key of an earlier boot).
#   3. scss-arm-p.ps1 : volatile SCSS config + Resources\BinaryPath = C:\Q2qSensors\cfg\RSCS-l2all.bin (the PEP votes sensor_vdd =
#                       pm8350c L2 with the SCSS PSTATEs), SCSSRestartEnabled 0 while it arms, one pnputil /restart-device of SCSS.
# qcSensors (SEN2) then starts by itself (it depends on SCSS). Fail safe: every unexpected state stops before the SLPI load. One run per
# boot. Kill switch: C:\Windows\Q2qSensUp\disabled. It does nothing when the dual-boot agent has a switch-to-Android request or when a
# trial hook other than an observe-only one (dataup-observe*) is armed and not consumed (a sensors trial loads the SLPI itself).
# Log: C:\Windows\Q2qSensUp\log\sensup.log (rotated at 256 KiB); per-boot child outputs in rhmout\, subl9out\, scssout\ (the previous boot's
# kept as *.prev).
param([string]$Root = "$env:windir\Q2qSensUp")
$ErrorActionPreference = 'Continue'
$logDir = Join-Path $Root 'log'
$log = Join-Path $logDir 'sensup.log'
function Up { [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) }
function Note($t) {
    try {
        if (-not (Test-Path -LiteralPath $logDir)) { New-Item -ItemType Directory -Force $logDir | Out-Null }
        if ((Test-Path -LiteralPath $log) -and (Get-Item -LiteralPath $log).Length -gt 262144) {
            $l1 = Join-Path $logDir 'sensup.1.log'
            if (Test-Path -LiteralPath $l1) { Remove-Item -LiteralPath $l1 -Force }
            Rename-Item -LiteralPath $log -NewName 'sensup.1.log'
        }
        $line = (Get-Date -Format o) + ' up ' + (Up) + ' ' + $t + "`r`n"
        $fs = [System.IO.File]::Open($log, 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close()
    } catch { }
}
function Stop-Up($t) {
    Note "STOP $t"
    try { Set-Content -LiteralPath (Join-Path $Root 'state\last-result.txt') -Value ("$(Get-Date -Format o) stop: $t") } catch { }
    exit 0
}
New-Item -ItemType Directory -Force (Join-Path $Root 'state') | Out-Null
if (Test-Path -LiteralPath (Join-Path $Root 'disabled')) { Note 'kill switch present: nothing done'; exit 0 }
$bootTime = (Get-CimInstance Win32_OperatingSystem -ErrorAction SilentlyContinue).LastBootUpTime
$bootKey = if ($bootTime) { $bootTime.ToUniversalTime().ToString('yyyyMMddTHHmmss') } else { 'unknown' }
$stateFile = Join-Path $Root 'state\last-boot.txt'
$prev = (Get-Content -LiteralPath $stateFile -ErrorAction SilentlyContinue | Select-Object -First 1)
if ($bootKey -eq 'unknown' -or $prev -eq $bootKey) { Note "already ran in this boot or boot time unknown ($bootKey): nothing done"; exit 0 }
Set-Content -LiteralPath $stateFile -Value $bootKey
Note "start q2qsensup boot=$bootKey"
function EspFind {
    try {
        $cdisk = (Get-Partition -DriveLetter $env:SystemDrive[0] -ErrorAction Stop).DiskNumber
        $esp = @(Get-Partition -DiskNumber $cdisk -ErrorAction Stop | Where-Object { $_.GptType -eq '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}' })
    } catch { $esp = @() }
    if ($esp.Count -ne 1) { return $null }   # port: THE ESP of the system disk, by GPT type; no partition number, offset or size
    return @($esp[0].AccessPaths | Where-Object { $_ -like '\\?\Volume*' })[0]
}
$espRoot = EspFind
if (-not $espRoot) { Stop-Up 'ESP not identified' }
if (Test-Path -LiteralPath (Join-Path $espRoot 'q2q\switch-to-android.once')) { Stop-Up 'switch-to-Android request present: the dual-boot agent owns this boot' }
$armedTxt = "$env:windir\Q2qTrialHook\armed.txt"
if (Test-Path -LiteralPath $armedTxt) {
    $an = (Get-Content -LiteralPath $armedTxt -Raw).Trim(); $sj = "$env:windir\Q2qTrialHook\$an\started.jsonl"
    if ($an -like 'dataup-observe*') { Note "observe-only hook $an armed in this boot: not an SLPI loader, bring-up continues" }
    elseif (-not (Test-Path -LiteralPath $sj) -or ((Get-Item -LiteralPath $sj).LastWriteTime -gt $bootTime)) { Stop-Up "trial hook $an armed or running in this boot" }
}
$want = [ordered]@{
    'rhmguard.ps1' = 'A58582F9FEB92DE8853977611C69139424DE378AF9BB70DEE6A3926EC71BF0C6'; 'subl9.ps1' = 'B03B48F1765A532F9892EB6461700BC5F43F774E291F8180278AFB7A0DC2016F'; 'q2qsubl9.sys' = '3DF02D515F7D355328C06128CED9B567F6780301FC117DB65CC720E461A18FAF'; 'scss-arm-p.ps1' = 'ED2A63A9BFD1B13551E2798EB9EDC8B662A861BE67740C7FDC0CF3A7F87E3A7E'
}
foreach ($n in $want.Keys) {
    $f = Join-Path $Root $n; $h = if (Test-Path -LiteralPath $f) { (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash } else { 'missing' }
    if ($h -ne $want[$n]) { Stop-Up "$n hash $($h.Substring(0, [math]::Min(8, $h.Length)))" }
}
foreach ($d in 'rhmout', 'subl9out', 'scssout') {
    $p = Join-Path $Root $d
    if (Test-Path -LiteralPath $p) { if (Test-Path -LiteralPath "$p.prev") { Remove-Item -LiteralPath "$p.prev" -Recurse -Force }; Rename-Item -LiteralPath $p -NewName "$d.prev" }
}
function Child($name, [string[]]$extra, $done, $limit) {
    $sn = Join-Path $Root $name
    $al = @('-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', "`"$sn`"") + $extra
    $p = Start-Process -FilePath (Get-Process -Id $PID).Path -ArgumentList $al -NoNewWindow -PassThru
    $t0 = Up; while (-not $p.HasExited -and ((Up) - $t0) -lt $limit) { Start-Sleep -Milliseconds 500 }
    $ok = if ($done) { Test-Path -LiteralPath (Join-Path $Root $done) } else { $p.HasExited }
    Note ("child $name exited=" + $p.HasExited + ' ok=' + $ok)
    return $ok
}
if (-not (Child 'rhmguard.ps1' @() 'rhmout\done.txt' 30)) { Stop-Up 'rhmguard: a window is Windows RAM in this boot (or the map is unreadable): SLPI not loaded' }
if (-not (Child 'subl9.ps1' @() 'subl9out\done.txt' 30)) { Note 'subsensor_vdd not confirmed on (see subl9out\run.txt): the SLPI is loaded anyway, it may lose sensors on that rail' }
$null = Child 'scss-arm-p.ps1' @('-OutDir', "`"$(Join-Path $Root 'scssout')`"") '' 90
$arm = Get-Content -LiteralPath (Join-Path $Root 'scssout\scss-arm-c.txt') -ErrorAction SilentlyContinue
Note ('scss-arm: ' + ((@($arm | Where-Object { $_ -match 'GUARD|armed|sample|pnputil|cleanup' }) | ForEach-Object { $_.Substring([math]::Min(33, $_.Length)) }) -join ' | '))
$sen = @(Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'ACPI\QCOM1A93*' -or $_.InstanceId -like 'ACPI\QCOM1A1F*' })
Note ('nodes: ' + (($sen | ForEach-Object { $_.InstanceId.Split('\')[1] + ' ' + $_.Status + ' ' + $_.Problem }) -join ' ; '))
$res = if (@($arm | Where-Object { $_ -match 'sample \+30 s status=OK problem=0' }).Count) { 'ok: SCSS OK at +30 s' } else { 'scss not OK at +30 s' }
Note "done ($res)"
try { Set-Content -LiteralPath (Join-Path $Root 'state\last-result.txt') -Value ("$(Get-Date -Format o) $res") } catch { }

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCA2nPUIHirY2f5y
# KNhzDhIK72IOyFe5+J2aYJxjq7VMvaCCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCCw/43e/fFbrZgSRfCIIqvuLTjGkQrsBySdf/kbTrHOpjANBgkqhkiG
# 9w0BAQEFAASCAYBecIgVfIFI1wnhI2b+NGn69pojHJ5Tg5856kgXpiNESzyV2Bsk
# 3ck72kw7sUWVwXnkoauLxgDGxEf62I4rOkPhcWAithDgTOszePwL1H5oQieGuHjb
# kI5weHJLESZd5mr5W9u7ncnwy0rs/e1OTKA8ThhJ2IrzTzGgRCa3064//4BSw4s5
# 01wmDiaZ/iugapZ2j1uAp+0l7XaKHAW3wSWPpkapS69gpImqpehImU7P0tI3jUbZ
# YWBhzVfYvRaQr7mJ0s6pjNe2fKDo/OLkCePLj309vW1dFZaZv3HWBag5UgJS4Zq3
# TA1gZ9Vk/NTFHo8xrUry4mcLfnw95ovlYznoqqaWmcklsJGWfjn8pkbcLMW8J7wD
# 4eFkRNqdgyWbY/0Ji/Vgn95L4kv1ZYVNE3GhFLrS/6bXemu8S0Wm5LadMyRUYB43
# tF4DxK3Gg7zg/+W5kRJ4k2Tk2HjShnkET1njYHwv7gIvzw8kxPcZOBPTswleSALj
# zWSa1nJXTsQN4oA=
# SIG # End signature block
