# q2q dpxdaily-install (2026-12-03, kit build/q2q-usbcvideo-kit-daily1-20261203): the online half of the USB-C video promotion, in
# the dataup-install pattern (build/q2q-dataup-persist-20261126/install-hook). The offline runner (daily1-promote.ps1 or
# pdl23-run.ps1) already copied C:\Windows\Q2qDpxDaily\{q2qdpxdaily.ps1, q2ql1probe.sys, dpxdaily-install.ps1}. This checks their
# pinned hashes, registers the task q2q\DpxDaily (boot trigger, SYSTEM, highest, battery start allowed and never stopped on
# battery, no time limit, normal priority, one instance) from an explicit XML and starts it once in this boot. Called by a
# one-shot Q2qTrialHook payload (LocalSystem): the promotion's install hook, or the pdl23 observer hook. No restart, no write to
# boot/misc, no registry write of its own. Online removal: schtasks /Delete /TN q2q\DpxDaily /F; offline: the kill switch
# C:\Windows\Q2qDpxDaily\disabled (the revert writes it).
param([Parameter(Mandatory = $true)][string]$Out)
$ErrorActionPreference = 'Continue'
New-Item -ItemType Directory -Force $Out | Out-Null
function Up { [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) }
function Note($t) {
    $line = (Get-Date -Format o) + ' up ' + (Up) + ' ' + $t + "`r`n"
    try { $fs = [System.IO.File]::Open((Join-Path $Out 'install.txt'), 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close() } catch {}
}
$dir = "$env:windir\Q2qDpxDaily"
$want = @{ 'q2qdpxdaily.ps1' = '348AD4CE2746ED45173E2ADE95417C77DC29645EA22B819001AAC825BBA97C9F'; 'q2ql1probe.sys' = 'CC1848F7B26980EA2277E62E9F7A434147937B91FCC89191A06B02EC13D38361' }
Note 'start dpxdaily-install'
foreach ($n in $want.Keys) {
    $f = Join-Path $dir $n; $h = if (Test-Path -LiteralPath $f) { (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash } else { 'missing' }
    Note "$n sha256=$(if ($h.Length -ge 8) { $h.Substring(0, 8) } else { $h }) ok=$($h -eq $want[$n])"
    if ($h -ne $want[$n]) { Note "GUARD $n hash; nothing installed"; exit 2 }
}
if (Test-Path -LiteralPath (Join-Path $dir 'disabled')) { Note 'GUARD kill switch present; nothing installed'; exit 3 }
$xml = @'
<?xml version="1.0" encoding="UTF-16"?>
<Task version="1.2" xmlns="http://schemas.microsoft.com/windows/2004/02/mit/task">
  <RegistrationInfo>
    <Description>q2q USB-C DP daily (C:\Windows\Q2qDpxDaily\q2qdpxdaily.ps1): rails check, DpxIn, power request while an external monitor is up</Description>
    <URI>\q2q\DpxDaily</URI>
  </RegistrationInfo>
  <Triggers>
    <BootTrigger>
      <Enabled>true</Enabled>
    </BootTrigger>
  </Triggers>
  <Principals>
    <Principal id="Author">
      <UserId>S-1-5-18</UserId>
      <RunLevel>HighestAvailable</RunLevel>
    </Principal>
  </Principals>
  <Settings>
    <MultipleInstancesPolicy>IgnoreNew</MultipleInstancesPolicy>
    <DisallowStartIfOnBatteries>false</DisallowStartIfOnBatteries>
    <StopIfGoingOnBatteries>false</StopIfGoingOnBatteries>
    <AllowHardTerminate>true</AllowHardTerminate>
    <StartWhenAvailable>false</StartWhenAvailable>
    <RunOnlyIfNetworkAvailable>false</RunOnlyIfNetworkAvailable>
    <IdleSettings>
      <StopOnIdleEnd>false</StopOnIdleEnd>
      <RestartOnIdle>false</RestartOnIdle>
    </IdleSettings>
    <AllowStartOnDemand>true</AllowStartOnDemand>
    <Enabled>true</Enabled>
    <Hidden>false</Hidden>
    <RunOnlyIfIdle>false</RunOnlyIfIdle>
    <WakeToRun>false</WakeToRun>
    <ExecutionTimeLimit>PT0S</ExecutionTimeLimit>
    <Priority>5</Priority>
  </Settings>
  <Actions Context="Author">
    <Exec>
      <Command>powershell.exe</Command>
      <Arguments>-NoProfile -NonInteractive -WindowStyle Hidden -ExecutionPolicy Bypass -File C:\Windows\Q2qDpxDaily\q2qdpxdaily.ps1</Arguments>
    </Exec>
  </Actions>
</Task>
'@
$ok = $false
try { $null = Register-ScheduledTask -TaskPath '\q2q\' -TaskName 'DpxDaily' -Xml $xml -User 'NT AUTHORITY\SYSTEM' -Force -ErrorAction Stop; $ok = $true; Note 'Register-ScheduledTask ok' }
catch { Note ('Register-ScheduledTask failed: ' + $_.Exception.Message) }
if (-not $ok) {
    $xf = Join-Path $Out 'DpxDaily.xml'
    [System.IO.File]::WriteAllText($xf, $xml, [System.Text.Encoding]::Unicode)
    $r = (& schtasks.exe /Create /TN 'q2q\DpxDaily' /XML $xf /RU SYSTEM /F 2>&1 | Out-String) -replace '\s+', ' '
    Note "schtasks /Create /XML: exit $LASTEXITCODE $r"
}
try {
    $t = Get-ScheduledTask -TaskPath '\q2q\' -TaskName 'DpxDaily' -ErrorAction Stop
    $s = $t.Settings
    Note "task state=$($t.State) user=$($t.Principal.UserId) runlevel=$($t.Principal.RunLevel) trigger=$(@($t.Triggers | ForEach-Object { $_.CimClass.CimClassName }) -join ',') DisallowStartIfOnBatteries=$($s.DisallowStartIfOnBatteries) StopIfGoingOnBatteries=$($s.StopIfGoingOnBatteries) ExecutionTimeLimit=$($s.ExecutionTimeLimit) Priority=$($s.Priority)"
    try { Export-ScheduledTask -TaskPath '\q2q\' -TaskName 'DpxDaily' | Out-File -LiteralPath (Join-Path $Out 'task-DpxDaily.xml') -Encoding unicode } catch { }
    if ($s.DisallowStartIfOnBatteries -or $s.StopIfGoingOnBatteries) { Note 'GUARD battery settings are not false: the task is left registered but NOT started; fix before relying on it'; exit 4 }
} catch { Note ('GUARD task not found after registration: ' + $_.Exception.Message); exit 5 }
try { Start-ScheduledTask -TaskPath '\q2q\' -TaskName 'DpxDaily' -ErrorAction Stop; Note 'task started in this boot' } catch { Note ('Start-ScheduledTask failed: ' + $_.Exception.Message); exit 6 }
Start-Sleep -Seconds 3
try { $i = Get-ScheduledTask -TaskPath '\q2q\' -TaskName 'DpxDaily' | Get-ScheduledTaskInfo; Note "after start: state=$((Get-ScheduledTask -TaskPath '\q2q\' -TaskName 'DpxDaily').State) last=$($i.LastRunTime) result=0x$('{0:X}' -f $i.LastTaskResult)" } catch { }
Note 'done'
exit 0

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCBWl5++6/2CaLMA
# FUFPgCD+G9UIvAyPk2rh3iF8ikiE0KCCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCAGV3Tun7trlThb8ySpFLL7RXICphu3O8i0EIduQ8SBLTANBgkqhkiG
# 9w0BAQEFAASCAYAub1t6nZEvNeU6OlbR5U23bgYwcSpujEdNKxy4uXrlBxb7T0UF
# e6ecbcdwRNELKIU265vy4WH5jUViKat72jAfJEE8DLNLBfiD46kfLhz5zW4LDSBG
# HUYXId9001lXd3rQVBTvZGIKG+fNzQc8zx1MxqiSpbk/CFjwOrO3APUzVkXAxeTx
# P1rPy47eK79WRwFO5OZDZ+xNCXhP9is1iJ2xyy1CqN7Z4p2w2dOrhaYXEfxfi2io
# 6qkc6p3y2CnYkekl3Ru6ojplpVL3kHP4rWS5VhcVlK45IN998GQnlDnahs5/3xe5
# U8F52G5wiztvV+Yz5up3jQhKWH3yM25w1cUsvfhz5nNq91Ca2K+VcC32XJ4FZpu5
# gY632+tfNvR7ISlFAsbbQiBcdVv+WbXqU8IEbJD3JwkLSB/nzbNDRk38OZv4Hn14
# YL9MA7MJWeVsLRiJwLgEd5qpY53hjD1zD9fJPn1OZ/a7PmU4t5jh4aHxtczPIUUW
# yo0aVixMX6YwT9g=
# SIG # End signature block
