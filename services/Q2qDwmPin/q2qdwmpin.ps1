# q2qdwmpin (2026-12-03, scripts/build_q2q_dwmpin.py; night agent 3): DAILY component that keeps the CPU affinity of DWM's
# composition thread on the X1 prime core (CPU 7, mask 0x80), the change measured in trial pf6
# (backups/trial-hook-dataup-observe-pf6-20261203T044305896809Z: scroll better in 5 of 5 pairs on both panels, drag unchanged,
# DWM CPU -5..-10 %). Runs at every boot as SYSTEM (scheduled task q2q\DwmPin, boot trigger) from C:\Windows\Q2qDwmPin.
# Thread choice = pf6's: per dwm.exe process, the thread with the highest cumulative TotalProcessorTime (pf5 WPR: one composition
# thread holds ~92 % of DWM's samples). Extra guards here: the dwm process must be >= 45 s old, the thread must hold >= 0.5 s CPU
# and >= 40 % of the process CPU; otherwise it retries every poll. Re-checked every 60 s (another thread dominating -> the pin
# moves, the old thread goes back to all cores). A new dwm.exe (restart after a crash/TDR, or another session) is seen within one
# poll (10 s) and pinned again. Only the THREAD affinity of that one thread is changed; process affinity, priority and every other
# process are untouched. Nothing persistent is written: the affinity dies with the thread.
# Switches in C:\Windows\Q2qDwmPin:
#   disabled : kill switch (the revert writes it). Checked at start and every poll: every pinned thread back to all cores, exit.
#   paused   : temporary off (A/B, or to compare by hand): pinned threads back to all cores while it exists; pins again when removed.
#   observe  : log the thread that would be pinned, change nothing (dry run).
# Guards: exactly 8 logical CPUs (SM8350: 0-3 A55, 4-6 A78, 7 X1) or nothing is done.
# Log: C:\Windows\Q2qDwmPin\log\dwmpin.log, state changes only (and one line per hour while pinned), rotated at 128 KiB.
$ErrorActionPreference = 'Continue'
$dir = $PSScriptRoot
$logDir = Join-Path $dir 'log'
$log = Join-Path $logDir 'dwmpin.log'
$Mask = 0x80
$AllMask = 0xFF
$PollSec = 10
$RecheckSec = 60
$MinAgeSec = 45
$MinCpuSec = 0.5
$MinShare = 0.40
function Up { [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) }
function Note($t) {
    try {
        if (-not (Test-Path -LiteralPath $logDir)) { New-Item -ItemType Directory -Force $logDir | Out-Null }
        if ((Test-Path -LiteralPath $log) -and (Get-Item -LiteralPath $log).Length -gt 131072) { Move-Item -LiteralPath $log -Destination (Join-Path $logDir 'dwmpin.1.log') -Force }
        $line = (Get-Date -Format o) + ' up ' + (Up) + ' ' + $t + "`r`n"
        $fs = [System.IO.File]::Open($log, 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close()
    } catch { }
}
function Sw($n) { Test-Path -LiteralPath (Join-Path $dir $n) }

# ---- one instance per boot; kill switch; CPU layout guard ----
$mx = New-Object System.Threading.Mutex($false, 'Global\Q2qDwmPin')
$own = $false
try { $own = $mx.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $own = $true }
if (-not $own) { exit 0 }
if (Sw 'disabled') { Note 'kill switch present: nothing done'; exit 0 }
$ncpu = [Environment]::ProcessorCount
$mhz = @(0..([math]::Max(0, $ncpu - 1)) | ForEach-Object { try { [int](Get-ItemProperty -LiteralPath "HKLM:\HARDWARE\DESCRIPTION\System\CentralProcessor\$_" -ErrorAction Stop).'~MHz' } catch { -1 } }) -join ','
Note "start: cpus=$ncpu ~MHz=[$mhz] mask=0x$('{0:X}' -f $Mask) observe=$(Sw 'observe') paused=$(Sw 'paused')"
if ($ncpu -ne 8) { Note 'not 8 logical CPUs: the X1 is not known to be CPU 7; nothing done'; exit 0 }
try { [System.Diagnostics.Process]::GetCurrentProcess().PriorityClass = 'BelowNormal' } catch { }

# pinned: pid -> @{ Tid; Since; Start }  (Start = process start time, so a reused pid is not mistaken for the old dwm)
$pinned = @{}
$lastCheck = @{}
function ThreadOf($p, $tid) { foreach ($t in $p.Threads) { if ($t.Id -eq $tid) { return $t } }; return $null }
function SetAff($t, $m) { try { $t.ProcessorAffinity = [IntPtr]$m; return $true } catch { Note ("affinity 0x{0:X} on tid {1} failed: {2}" -f $m, $t.Id, $_.Exception.Message); return $false } }
function UnpinAll($why) {
    foreach ($pid0 in @($pinned.Keys)) {
        $e = $pinned[$pid0]
        if ($e.Observe) { continue }
        try { $p = [System.Diagnostics.Process]::GetProcessById($pid0); if ($p.StartTime -eq $e.Start) { $t = ThreadOf $p $e.Tid; if ($t) { $null = SetAff $t $AllMask } } } catch { }
        Note "unpinned dwm pid $pid0 tid $($e.Tid) ($why)"
    }
    $pinned.Clear(); $lastCheck.Clear()
}
function Busiest($p) {
    $ts = @($p.Threads | ForEach-Object { try { [pscustomobject]@{ T = $_; S = $_.TotalProcessorTime.TotalSeconds } } catch { } } | Sort-Object S -Descending)
    $tot = 0.0; foreach ($x in $ts) { $tot += $x.S }
    if ($ts.Count -eq 0 -or $tot -le 0) { $k = "t$($p.Id)"; if (-not $lastSkip[$k]) { Note "dwm pid $($p.Id): no readable thread times ($($p.Threads.Count) threads)"; $lastSkip[$k] = $true }; return $null }
    return [pscustomobject]@{ T = $ts[0].T; S = $ts[0].S; Share = $ts[0].S / $tot; Second = $(if ($ts.Count -gt 1) { $ts[1].S } else { 0 }); Count = $ts.Count }
}
$wasPaused = $false
$beat = 0
$lastSkip = @{}
while ($true) {
    if (Sw 'disabled') { UnpinAll 'kill switch'; Note 'kill switch present: exit'; exit 0 }
    $paused = Sw 'paused'
    if ($paused -and -not $wasPaused) { UnpinAll 'paused'; Note 'paused' }
    if (-not $paused -and $wasPaused) { Note 'resumed' }
    $wasPaused = $paused
    if (-not $paused) {
        $procs = @([System.Diagnostics.Process]::GetProcessesByName('dwm'))
        $alive = @{}
        foreach ($p in $procs) {
            $alive[$p.Id] = $true
            try { $start = $p.StartTime; if ($null -eq $start) { throw 'StartTime not readable (PowerShell returned null)' } } catch { $k = "q$($p.Id)"; if (-not $lastSkip[$k]) { Note ("dwm pid $($p.Id): cannot query it: " + $_.Exception.Message); $lastSkip[$k] = $true }; continue }
            $e = $pinned[$p.Id]
            if ($e -and $e.Start -ne $start) { $pinned.Remove($p.Id); $e = $null }
            if ($e -and $e.Observe -and -not (Sw 'observe')) { $pinned.Remove($p.Id); $e = $null }   # observe file removed: pin for real
            $due = (-not $e) -or (((Up) - $lastCheck[$p.Id]) -ge $RecheckSec)
            if (-not $due) { continue }
            $lastCheck[$p.Id] = Up
            $age = ((Get-Date) - $start).TotalSeconds
            if ($age -lt $MinAgeSec) { continue }
            $b = Busiest $p
            if (-not $b) { continue }
            if ($b.S -lt $MinCpuSec -or $b.Share -lt $MinShare) {
                $k = "$($p.Id)"; if (-not $lastSkip[$k]) { Note ("dwm pid {0} session {1}: no dominant thread yet (top tid {2} {3:N1} s, share {4:P0}, next {5:N1} s, {6} threads)" -f $p.Id, $p.SessionId, $b.T.Id, $b.S, $b.Share, $b.Second, $b.Count); $lastSkip[$k] = $true }
                continue
            }
            if ($e -and $e.Tid -eq $b.T.Id) {
                # same thread: re-apply quietly (ProcessThread.ProcessorAffinity cannot be read back; idempotent if unchanged)
                if (-not $e.Observe) { $null = SetAff $b.T $Mask }
                continue
            }
            if (Sw 'observe') {
                Note ("observe: would pin dwm pid {0} session {1} tid {2} ({3:N1} s, share {4:P0}, next {5:N1} s, age {6:N0} s)" -f $p.Id, $p.SessionId, $b.T.Id, $b.S, $b.Share, $b.Second, $age)
                $pinned[$p.Id] = @{ Tid = $b.T.Id; Since = (Up); Start = $start; Observe = $true }
                continue
            }
            if ($e) { $old = ThreadOf $p $e.Tid; if ($old) { $null = SetAff $old $AllMask }; Note "dwm pid $($p.Id): busiest thread moved $($e.Tid) -> $($b.T.Id); old thread back to all cores" }
            if (SetAff $b.T $Mask) {
                $pinned[$p.Id] = @{ Tid = $b.T.Id; Since = (Up); Start = $start }
                Note ("pinned dwm pid {0} session {1} tid {2} -> 0x{3:X} ({4:N1} s, share {5:P0}, next {6:N1} s, age {7:N0} s)" -f $p.Id, $p.SessionId, $b.T.Id, $Mask, $b.S, $b.Share, $b.Second, $age)
                $lastSkip.Remove("$($p.Id)")
            }
        }
        foreach ($pid0 in @($pinned.Keys)) { if (-not $alive[$pid0]) { Note "dwm pid $pid0 gone (tid $($pinned[$pid0].Tid)); waiting for the new dwm.exe"; $pinned.Remove($pid0); $lastCheck.Remove($pid0) } }
        foreach ($p in $procs) { try { $p.Dispose() } catch { } }
    }
    if ((Up) -ge $beat) { $beat = (Up) + 3600; if ($pinned.Count) { Note ('alive: ' + (@($pinned.Keys | ForEach-Object { "pid $_ tid $($pinned[$_].Tid)" }) -join '; ')) } }
    Start-Sleep -Seconds $PollSec
}

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCBPiOEpqDrPTf1B
# 1cMzQGEAzM7imPCyN6GIeon3uQ5uUKCCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCADSHAC1qdV8vfJhhnGxitZy6XSQObQ8bEccq00Q0wv7TANBgkqhkiG
# 9w0BAQEFAASCAYBH+GWGN3wYlCymUXMyNpSD6DzOTA7A9tR5Q4Oh7U4npFlzbpFh
# gjWPwg2JMUSHXTIt/4ZT73AayDPxXfi3ryILYgiS1xbrJ0dP9oSRoT92j9z3dpDX
# QAC2lB6kcy7MCDIYTCL2s+YfBJikrZzuWUh+LJHsGVcla1CQI732qKU9jsbdJgK5
# MMcrGYPJYRzwXYqGoaiFhiwHMz2Dr6addhrFKZVoAoETtmZj99flPqIM7RFUovKd
# JzYb+CgQyX39QfcWL9XdGdQk2WUMns2qoQCJSGc/rtuNoHQPj+Gz3TF65E9Eah8S
# XKjTpSwwE7XjkxX3xcbOpnbJrHhkf7xkT71nCTR1JsCKIj1Cu4nGgsA2ZkSXxo15
# k2q83hBYnk/+FH2J+SNx9JbAGsFVxFi7kVI9lPJ7Z5QjkIcb4JmNOvG3M/XLLPM7
# Wg1m3WhbozID7XNZ+/7Jg3zH2i1lfqxV/h1NZK9V+rYhBr+zfbMEFRZkAIhMNeMb
# q3nOgoB9BFUHOW4=
# SIG # End signature block
