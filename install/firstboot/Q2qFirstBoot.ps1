# Q2qFirstBoot.ps1 - q2q driver pack, FIRST-BOOT half. Runs ON THE PHONE as SYSTEM (SetupComplete.cmd after OOBE), or by hand from an
# elevated PowerShell:  powershell -ExecutionPolicy Bypass -File C:\Windows\Q2qSetup\pack\firstboot\Q2qFirstBoot.ps1 [-Force] [-Auto]
# It refuses to run on anything that is not a Samsung Galaxy Z Fold3, so it cannot change a PC by mistake.
#
# Steps (each one logged to C:\Windows\Q2qSetup\log\firstboot.log; the script can be run again, every step checks before it writes):
#   1. hardware guard, pack manifest check;
#   2. project test certificate -> LocalMachine Root + TrustedPublisher (public certificate only);
#   3. BCD of the running system: testsigning, nointegritychecks, recoveryenabled no, bootstatuspolicy, badmemorylist (sensors);
#   4. driver packages of pack.json in order: pnputil /add-driver ... /install (overlay packages win over the BSP ones by date);
#   5. compatibility steps the current binaries still need (docs/clean-install.md, section "Still tied to the installation"):
#      q2qrfsfile store binary, QCREMOTEFS disabled service entry, qcppx disabled, IPA node held disabled; GPU package check;
#   6. scheduled tasks q2q\DataUp, q2q\SensUp, q2q\DualbootAgent from the pack XML (no battery conditions);
#   7. report; with -Auto, one restart.
[CmdletBinding()]
param([switch]$Auto, [switch]$Force)
$ErrorActionPreference = 'Continue'
$Pack = Split-Path -Parent (Split-Path -Parent $PSCommandPath)
$Setup = Join-Path $env:windir 'Q2qSetup'
$logDir = Join-Path $Setup 'log'; $stateDir = Join-Path $Setup 'state'
$log = Join-Path $logDir 'firstboot.log'
$script:problems = 0
$script:canLog = $false
function Note($t) { $l = (Get-Date -Format o) + ' ' + $t; if ($script:canLog) { Add-Content -LiteralPath $log -Value $l -Encoding UTF8 }; Write-Output $l }
function Problem($t) { $script:problems++; Note "PROBLEM $t" }
function Sha($p) { if (Test-Path -LiteralPath $p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash } else { 'missing' } }
function Stop-Here($t, [int]$code) { Note "STOP $t"; exit $code }

# ---- 1. guards: NOTHING is written (not even the log) before the hardware guard has passed ----
$cs = Get-CimInstance Win32_ComputerSystem -ErrorAction SilentlyContinue
$ident = "$($cs.Manufacturer) | $($cs.Model)"
if ($ident -notmatch '(?i)samsung' -or $ident -notmatch '(?i)Galaxy Z Fold3') { Stop-Here "this machine is not a Samsung Galaxy Z Fold3: nothing done" 20 }
if ($env:PROCESSOR_ARCHITECTURE -ne 'ARM64') { Stop-Here "processor architecture $($env:PROCESSOR_ARCHITECTURE): nothing done" 20 }
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin) { Stop-Here 'not elevated: nothing done' 21 }
New-Item -ItemType Directory -Force -Path $logDir, $stateDir | Out-Null
$script:canLog = $true
Note "start Q2qFirstBoot (auto=$([bool]$Auto) force=$([bool]$Force)) pack=$Pack on $ident"
$done = Join-Path $stateDir 'firstboot-done.txt'
if ((Test-Path -LiteralPath $done) -and -not $Force) { Stop-Here 'already done (use -Force to run again)' 0 }
$meta = Get-Content -LiteralPath (Join-Path $Pack 'pack.json') -Raw | ConvertFrom-Json
$bad = 0
foreach ($line in Get-Content -LiteralPath (Join-Path $Pack 'MANIFEST.sha256')) {
    if ($line -match '^([0-9a-f]{64})  (.+)$') { if ((Sha (Join-Path $Pack $matches[2])) -ne $matches[1].ToUpper()) { $bad++; Note "manifest mismatch: $($matches[2])" } }
}
if ($bad) { Stop-Here "$bad pack files differ from MANIFEST.sha256: nothing done" 22 }
Note "pack $($meta.stamp): manifest OK"

# ---- 2. certificate ----
$cer = Join-Path $Pack $meta.certificate.file
try {
    $c = New-Object Security.Cryptography.X509Certificates.X509Certificate2($cer)
    if ($c.Thumbprint -ne $meta.certificate.thumbprint) { Stop-Here "certificate thumbprint $($c.Thumbprint) is not the pack's" 23 }
    foreach ($sn in 'Root', 'TrustedPublisher') {
        $st = New-Object Security.Cryptography.X509Certificates.X509Store($sn, 'LocalMachine'); $st.Open('ReadWrite')
        if (-not ($st.Certificates | Where-Object { $_.Thumbprint -eq $c.Thumbprint })) { $st.Add($c); Note "certificate added to LocalMachine\$sn" } else { Note "certificate already in LocalMachine\$sn" }
        $st.Close()
    }
} catch { Problem "certificate: $($_.Exception.Message)" }

# ---- 3. BCD of the running system ----
try {
    . (Join-Path $Pack 'firstboot\Q2qBcd.ps1')
    foreach ($r in (Set-Q2qBcd -StoreFile '' -PfnRanges $meta.bcd.badmemory_pfn_ranges)) { Note "bcd: $r" }
} catch { Problem "BCD: $($_.Exception.Message)" }
$null = & powercfg.exe /h off 2>&1; Note "powercfg /h off exit $LASTEXITCODE"

# ---- 4. drivers ----
$pnputil = Join-Path $env:windir 'System32\pnputil.exe'
function Add-Driver($inf, [switch]$Install) {
    $a = @('/add-driver', $inf); if ($Install) { $a += '/install' }
    $o = (& $pnputil @a 2>&1 | Out-String) -replace '\s+', ' '
    $ok = @(0, 259, 3010) -contains $LASTEXITCODE
    Note "pnputil $($a -join ' ') -> exit $LASTEXITCODE $($o.Substring(0, [math]::Min(300, $o.Length)))"
    if (-not $ok) { Problem "driver package $inf not added" }
}
foreach ($d in $meta.drivers) {
    $inf = Join-Path $Pack $d.inf
    if (-not (Test-Path -LiteralPath $inf)) { Problem "missing $($d.inf)"; continue }
    if ($d.store_swap) {
        # (B)-pending: q2qdataup pins the store folder of the ORIGINAL q2qrfsfile package, so the package is staged unchanged and the
        # device-proven binary replaces the file inside the store before the device is installed.
        Add-Driver $inf
        $folder = @(Get-ChildItem -LiteralPath (Join-Path $env:windir 'System32\DriverStore\FileRepository') -Directory -Filter ($d.store_swap.folder_glob) -ErrorAction SilentlyContinue)
        if ($folder.Count -ne 1) { Problem "store folder $($d.store_swap.folder_glob): $($folder.Count) matches" }
        else {
            if ($folder[0].Name -ne $d.store_swap.expected_folder) { Problem "store folder is $($folder[0].Name), q2qdataup expects $($d.store_swap.expected_folder): mobile data will stop at its guard" }
            $dst = Join-Path $folder[0].FullName $d.store_swap.file; $src = Join-Path $Pack $d.store_swap.source
            $h = Sha $dst
            if ($h -eq $d.store_swap.sha256_after) { Note "store swap: $($d.store_swap.file) already $($h.Substring(0, 8))" }
            elseif ($h -ne $d.store_swap.sha256_before) { Problem "store swap: $($d.store_swap.file) is $($h.Substring(0, 8)), neither the packaged nor the wanted binary: left alone" }
            else {
                try { Copy-Item -LiteralPath $src -Destination $dst -Force -ErrorAction Stop } catch {
                    try { Rename-Item -LiteralPath $dst -NewName ($d.store_swap.file + '.packaged') -ErrorAction Stop; Copy-Item -LiteralPath $src -Destination $dst -Force -ErrorAction Stop } catch { }
                }
                if ((Sha $dst) -eq $d.store_swap.sha256_after) { Note "store swap: $($d.store_swap.file) -> $($d.store_swap.sha256_after.Substring(0, 8))" } else { Problem "store swap of $($d.store_swap.file) not verified" }
            }
        }
        Add-Driver $inf -Install
    } else { Add-Driver $inf -Install }
}
$null = & $pnputil /scan-devices 2>&1
Start-Sleep -Seconds 10

# ---- 5. compatibility steps (see docs/clean-install.md) ----
$svcKey = 'HKLM:\SYSTEM\CurrentControlSet\Services'
# 5a. q2qdataup before port1 wants the stock RFS service to exist, disabled and stopped (pack.json compat.qcremotefs_placeholder).
#     port1 accepts a missing service; if the service exists it must still be disabled.
if (-not (Test-Path "$svcKey\QCREMOTEFS")) {
    if (-not $meta.compat.qcremotefs_placeholder) { Note 'QCREMOTEFS service absent (accepted by q2qdataup port1)' } else {
    $null = & sc.exe create QCREMOTEFS type= kernel start= disabled error= normal binPath= '\SystemRoot\System32\drivers\qcremotefs8350.sys' 2>&1
    Note "QCREMOTEFS placeholder service created disabled (exit $LASTEXITCODE)"
    }
} elseif ((Get-ItemProperty "$svcKey\QCREMOTEFS").Start -ne 4) { $null = & sc.exe config QCREMOTEFS start= disabled 2>&1; Note "QCREMOTEFS set to disabled (exit $LASTEXITCODE)" }
# 5b. qcppx brings this phone down (0x9F); the BSP list of the pack leaves it out. If it is there anyway, keep it disabled.
if ((Test-Path "$svcKey\qcppx") -and (Get-ItemProperty "$svcKey\qcppx").Start -ne 4) { $null = & sc.exe config qcppx start= disabled 2>&1; Note "qcppx was installed: set to disabled (exit $LASTEXITCODE)" }
# 5c. the IPA node stays disabled at boot; q2qdataup enables it after it has checked that the UEFI loaded PAS 15.
$ipa = @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'ACPI\Q2QI1A6A*' })
if ($ipa.Count -eq 1) { $null = & $pnputil /disable-device "$($ipa[0].InstanceId)" 2>&1; Note "IPA node $($ipa[0].InstanceId) disabled (exit $LASTEXITCODE)" } else { Problem "IPA node instances: $($ipa.Count) (UEFI without the Q2QIPA table?)" }
# 5d. GPU (portable pair): the miniport and the payload come from the driver store; check what the INF installed.
$kk = "$svcKey\Q2qA660Pnp"
if (Test-Path $kk) {
    $kp = Get-ItemProperty $kk
    $file = $kp.ImagePath -replace '^\\SystemRoot\\', ($env:windir + '\') -replace '^System32\\', ($env:windir + '\System32\') -replace '^\\\?\?\\', ''
    $h = Sha $file
    if ($h -eq $meta.gpu.kmd_sha256) { Note "Q2qA660Pnp image $file is the pack miniport" } else { Problem "Q2qA660Pnp image $file is $($h.Substring(0, [math]::Min(8, $h.Length))), expected $($meta.gpu.kmd_sha256.Substring(0, 8)) (the guard service will refuse it)" }
    $pp = Get-ItemProperty "$kk\Parameters" -ErrorAction SilentlyContinue
    if ($pp.JournalFolder -ne $meta.gpu.journal_folder) { Problem "Q2qA660Pnp Parameters\JournalFolder is '$($pp.JournalFolder)'" } else { Note "JournalFolder = $($pp.JournalFolder)" }
    if (-not $pp.PayloadFolder) { Problem 'Q2qA660Pnp Parameters\PayloadFolder missing' }
    else {
        $pf = $pp.PayloadFolder -replace '^\\\?\?\\', '' -replace '^\\SystemRoot\\', ($env:windir + '\')
        Note "PayloadFolder = $($pp.PayloadFolder)"
        foreach ($f in $meta.gpu.payload) { $h = Sha (Join-Path $pf $f.file); if ($h -ne $f.sha256) { Problem "GPU payload $($f.file) in $pf is $($h.Substring(0, [math]::Min(8, $h.Length))), expected $($f.sha256.Substring(0, 8))" } }
    }
    if (-not (Test-Path "$svcKey\Q2qGpuBaseline")) { Problem 'guard service Q2qGpuBaseline not created by the GPU package' }
} else { Problem 'Q2qA660Pnp service not present after the driver install (GPU node ACPI\QCOM1A36 missing?)' }
# 5f. per-unit data that no pack can carry.
foreach ($p in $meta.per_unit_paths) { $q = [Environment]::ExpandEnvironmentVariables($p.path); if (-not (Test-Path -LiteralPath $q)) { Note "PER-UNIT DATA MISSING: $q ($($p.what)). $($p.effect)" } }
# 5g. fingerprint / Windows Hello (2026-12-13): TrustZone apps, QcTrEE_mdtlen + secure services, q2qese, q2qfp, q2qspss and the
#     boot task q2q\FpSecure (fingerprint\Install-Q2qFingerprint.ps1; its own lines in this log). Active after the next restart.
$fps = Join-Path $Pack 'fingerprint\Install-Q2qFingerprint.ps1'
if (Test-Path -LiteralPath $fps) {
    & powershell.exe -NoProfile -ExecutionPolicy Bypass -File $fps -Dir (Join-Path $Pack 'fingerprint') -Log $log
    if ($LASTEXITCODE -ne 0) { Problem "fingerprint step: $LASTEXITCODE problem(s), see the 'fingerprint:' lines" } else { Note 'fingerprint step done' }
} else { Note 'fingerprint step: not in this pack' }

# ---- 6. tasks ----
foreach ($t in $meta.tasks) {
    $script = [Environment]::ExpandEnvironmentVariables($t.script)
    $sig = if (Test-Path -LiteralPath $script) { (Get-AuthenticodeSignature -LiteralPath $script).Status } else { 'missing' }
    Note "task $($t.name): script $script signature $sig sha256 $((Sha $script).Substring(0, 8))"
    if ($sig -eq 'missing') { Problem "task $($t.name) not registered: script missing"; continue }
    if ($sig -eq 'HashMismatch') { Problem "task $($t.name) not registered: the script was changed after it was signed"; continue }
    if ($sig -ne 'Valid') { Note "NOTE $($t.name): script signature is $sig (the task starts it with -ExecutionPolicy Bypass)" }
    $o = (& schtasks.exe /Create /TN $t.name /XML (Join-Path $Pack $t.xml) /F 2>&1 | Out-String) -replace '\s+', ' '
    Note "schtasks $($t.name): exit $LASTEXITCODE $o"
    if ($LASTEXITCODE -ne 0) { Problem "task $($t.name) not registered" }
}

# ---- 7. report ----
foreach ($n in 'Q2qA660Pnp', 'Q2qGpuBaseline', 'qcpep', 'qcGLINK', 'Q2QIPA', 'Q2QRFSFILE', 'q2q_stm_spi', 'q2q_stm_fold', 'q2qbatt') {
    $k = "$svcKey\$n"; if (Test-Path $k) { $p = Get-ItemProperty $k; Note "service $n start=$($p.Start) image=$($p.ImagePath)" } else { Note "service $n absent" }
}
Set-Content -LiteralPath $done -Value ("$(Get-Date -Format o) pack $($meta.stamp) problems $($script:problems)")
Note "done, problems: $($script:problems). A restart is needed (PEP, GLINK and the BCD memory list take effect at boot)."
if ($Auto) { $null = & shutdown.exe /r /t 20 /c 'q2q driver pack: first-boot setup finished' 2>&1 }
exit $(if ($script:problems) { 1 } else { 0 })

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCBva40OLbOCT79N
# V0OIQ+xeVSyVYuygPJFGrl5AU/FrCKCCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCDlKf0tGx0jhZ3g1MVFC9bxe611ejSWdR23oK3bdj8/aDANBgkqhkiG
# 9w0BAQEFAASCAYCGhnLLMT8W/ULtmmri1ZSwPd+wWZru0VTidr0xqwy+K2UHBPVc
# XdVqBu6C0PohPFfIPYQ4pzbLHrUHaKIOZYeIz9Yo2rdnuym3cqBV1oRR0m8nMFJT
# Z9YuUc30Za8pq81UYVZiPeS3sKh2IhL5ggtM8+41n0fNHD+BYG07rLRJAKDLFR1k
# 4j1IjDkvRGoTyHKZkNXr+ApZU/xVQhPRrQo1vJs5CoD1h6I5skKH/Alc65AniXaZ
# 0cxj96qrsLnvEAuPpH0troNyBCx8hi9OIoJlzaIk6P9pcvmO5/7P40LZtHtljf/K
# yHA9dhW8cHm81pc2Y1vXpYhJCpWJ4TULXaMrkTlWdSjIDyJhObnYzYBA/SiopzE+
# eVdJp6Zq4wFy4HLdqveBUjuv8HdNYW3JUZLagm8sVfA9mTAL3fFVFQFIVSNg5k0D
# xAI57yMIDMJseSczfamS1iRCiR7ozjajvukeEomREKdqnjGd/TvHVhv+zXSCHwxZ
# SlmML7kxwLohtQw=
# SIG # End signature block
