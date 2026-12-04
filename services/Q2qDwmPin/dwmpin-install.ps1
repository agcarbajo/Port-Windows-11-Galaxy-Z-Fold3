# q2q dwmpin-install (2026-12-03, scripts/build_q2q_dwmpin.py, kit build\q2q-dwmpin-kit-20261203): the online half of the DWM composition-thread pin,
# copied from the dpxdaily-install pattern (scripts/q2q_usbcvideo_daily1/dpxdaily-install.ps1). The offline runner
# (dwmpin-promote.ps1, or the trial runner) already copied C:\Windows\Q2qDwmPin\{q2qdwmpin.ps1, dwmpin-install.ps1}. This checks the
# pinned hash, registers the task q2q\DwmPin (boot trigger, SYSTEM, highest, battery start allowed and never stopped on battery, no
# time limit, priority 7 = below normal, one instance) from an explicit XML and starts it once in this boot. Called by a one-shot
# Q2qTrialHook payload (LocalSystem). No restart, no write to boot/misc, no registry write of its own. Online removal:
# schtasks /Delete /TN q2q\DwmPin /F; offline: the kill switch C:\Windows\Q2qDwmPin\disabled (the revert writes it).
param([Parameter(Mandatory = $true)][string]$Out)
$ErrorActionPreference = 'Continue'
New-Item -ItemType Directory -Force $Out | Out-Null
function Up { [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) }
function Note($t) {
    $line = (Get-Date -Format o) + ' up ' + (Up) + ' ' + $t + "`r`n"
    try { $fs = [System.IO.File]::Open((Join-Path $Out 'install.txt'), 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close() } catch {}
}
$dir = "$env:windir\Q2qDwmPin"
$want = @{ 'q2qdwmpin.ps1' = 'EC78E5FF4FEC4195C17D7E468341A58F754735CAF74F50507DA211D723F0E943' }
Note 'start dwmpin-install'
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
    <Description>q2q DWM composition thread on the X1 core (C:\Windows\Q2qDwmPin\q2qdwmpin.ps1); kill switch C:\Windows\Q2qDwmPin\disabled</Description>
    <URI>\q2q\DwmPin</URI>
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
    <Priority>7</Priority>
  </Settings>
  <Actions Context="Author">
    <Exec>
      <Command>powershell.exe</Command>
      <Arguments>-NoProfile -NonInteractive -WindowStyle Hidden -ExecutionPolicy Bypass -File C:\Windows\Q2qDwmPin\q2qdwmpin.ps1</Arguments>
    </Exec>
  </Actions>
</Task>
'@
$ok = $false
try { $null = Register-ScheduledTask -TaskPath '\q2q\' -TaskName 'DwmPin' -Xml $xml -User 'NT AUTHORITY\SYSTEM' -Force -ErrorAction Stop; $ok = $true; Note 'Register-ScheduledTask ok' }
catch { Note ('Register-ScheduledTask failed: ' + $_.Exception.Message) }
if (-not $ok) {
    $xf = Join-Path $Out 'DwmPin.xml'
    [System.IO.File]::WriteAllText($xf, $xml, [System.Text.Encoding]::Unicode)
    $r = (& schtasks.exe /Create /TN 'q2q\DwmPin' /XML $xf /RU SYSTEM /F 2>&1 | Out-String) -replace '\s+', ' '
    Note "schtasks /Create /XML: exit $LASTEXITCODE $r"
}
try {
    $t = Get-ScheduledTask -TaskPath '\q2q\' -TaskName 'DwmPin' -ErrorAction Stop
    $s = $t.Settings
    Note "task state=$($t.State) user=$($t.Principal.UserId) runlevel=$($t.Principal.RunLevel) trigger=$(@($t.Triggers | ForEach-Object { $_.CimClass.CimClassName }) -join ',') DisallowStartIfOnBatteries=$($s.DisallowStartIfOnBatteries) StopIfGoingOnBatteries=$($s.StopIfGoingOnBatteries) ExecutionTimeLimit=$($s.ExecutionTimeLimit) Priority=$($s.Priority)"
    try { Export-ScheduledTask -TaskPath '\q2q\' -TaskName 'DwmPin' | Out-File -LiteralPath (Join-Path $Out 'task-DwmPin.xml') -Encoding unicode } catch { }
    if ($s.DisallowStartIfOnBatteries -or $s.StopIfGoingOnBatteries) { Note 'GUARD battery settings are not false: the task is left registered but NOT started; fix before relying on it'; exit 4 }
} catch { Note ('GUARD task not found after registration: ' + $_.Exception.Message); exit 5 }
try { Start-ScheduledTask -TaskPath '\q2q\' -TaskName 'DwmPin' -ErrorAction Stop; Note 'task started in this boot' } catch { Note ('Start-ScheduledTask failed: ' + $_.Exception.Message); exit 6 }
Start-Sleep -Seconds 3
try { $i = Get-ScheduledTask -TaskPath '\q2q\' -TaskName 'DwmPin' | Get-ScheduledTaskInfo; Note "after start: state=$((Get-ScheduledTask -TaskPath '\q2q\' -TaskName 'DwmPin').State) last=$($i.LastRunTime) result=0x$('{0:X}' -f $i.LastTaskResult)" } catch { }
Note 'done'
exit 0

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCAXFtHG50x9i3EU
# FckTd7UuG5XfN+YJZGSwdRQYPqUubqCCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCBVKtPkw+HL8yvWyQCEZpG5ZIUrB+pMo9xSVPO0mSKQlDANBgkqhkiG
# 9w0BAQEFAASCAYAQkJdPAKSvVjP+37h82aCzDsi0l7b/Dal+A/+ZAjx3J0dJB5Nx
# wzpJJpuSPA9pvCQHYYEswtPq/+8NHJfihfvJChalI5uRjWvt7gl6IpPfRXFWROEn
# NH11RlIdOhhtrjYy3vljhcWSqmFKew4tBP8uHUQ/nW3hB0GnJEdx9dl+K+5KE69S
# oOivlRgenfsq1/N5ZUixCSSY5YiZ6x271BmfBwki8IyejUEZ195GVhCtHIeQg+Ud
# e/cJLuOm/ULqvk13E4Tk9McNtdy3LlYgotTNPZU688jYWHLbSK8M7Q1i/UtrIB4G
# XQILWpSfU5TdT+5t1PV2/kzcucl43QqTRIdTWwbIzMnPvTicBrS9NmZVmHQbLSWi
# +PVr6x1IXLfQrMcmQ+7uFvFZFyaUBwz+tRdOKjMqnaTMCS0mslJ2JicRlBxZjQRe
# DwdZ4GLrhM+3Whytgkgx9fApbneHjodbaKNsbmXwb5oHocsC03YXobJv7RxLX6PL
# dsQIwSYXQyBKOAI=
# SIG # End signature block
