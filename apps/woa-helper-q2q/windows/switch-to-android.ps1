# switch-to-android.ps1 (2026-11-29, v2 of the desktop "Switch to Android"): started elevated by "Switch to Android.cmd" (one
# double-click + the UAC prompt; no typed confirmation any more). It only orchestrates; every write guard stays in the switch tool
# q2q_switch_to_android (SMBIOS, running Windows on the UFS disk, boot by name + GUID + exact bounds, image size and SHA-256,
# backup of the current boot, ONE full readback, normal restart only after the readback matched).
# Order: (1) admin; (2) tool and image hashes (the tool checks the image again); (3) data marker ESP:\q2q\ipa-pil.once for the next
# Windows boot: present -> go on; absent while the q2q\DataUp task still runs -> wait for it (it arms the marker ~35-40 s after
# power-on) up to 90 s; still absent -> rearm-data-marker.ps1 (its own guards); the switch goes on in any case and the outcome is
# printed and logged; (4) --identify; (5) the switch with --yes --reboot. Log: <system drive>\q2q-dualboot\switch-log.txt.
$ErrorActionPreference = 'Continue'
$dual = "$env:SystemDrive\q2q-dualboot"
$exe = Join-Path $dual 'q2q_switch_to_android-arm64.exe'
$wantExe = '2FB713BB17F4E4E264A386181D9DD21DC40BD7FAF58B3721FD0F9BDB62F1C91B'
$img = Join-Path $dual 'magisk_patched-30700_yTFaX.img'
$wantImg = '2e6b41fdbef44939712c815d1f1ebb8255869a3c277ebdd6e058c4a837ec9081'
$unitCfg = Join-Path $dual 'unit-config.json'   # same optional per-unit override as the dual-boot agent
if (Test-Path -LiteralPath $unitCfg) {
    try {
        $u = Get-Content -LiteralPath $unitCfg -Raw | ConvertFrom-Json
        if ($u.android_boot_image -match '^[A-Za-z0-9._-]+\.img$' -and $u.android_boot_sha256 -match '^[0-9a-fA-F]{64}$') { $img = Join-Path $dual $u.android_boot_image; $wantImg = $u.android_boot_sha256.ToLower() }
    } catch { }
}
function Up { [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) }
function Say($t) {
    Write-Host $t
    $line = (Get-Date -Format o) + ' up ' + (Up) + ' desktop-switch ' + $t + "`r`n"
    try { $fs = [System.IO.File]::Open((Join-Path $dual 'switch-log.txt'), 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close() } catch { }
}
function Fail($t) { Say "REFUSED: $t"; exit 1 }
$id = [Security.Principal.WindowsIdentity]::GetCurrent()
if (-not (New-Object Security.Principal.WindowsPrincipal($id)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { Fail 'not elevated (accept the UAC prompt)' }
Say 'start: switch to Android'
if (-not (Test-Path -LiteralPath $exe) -or (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash -ne $wantExe) { Fail 'switch tool missing or changed' }
if (-not (Test-Path -LiteralPath $img) -or (Get-FileHash -LiteralPath $img -Algorithm SHA256).Hash.ToLower() -ne $wantImg) { Fail "Android boot image missing or changed ($img)" }
# ---- data marker for the next Windows boot ----
$mk = $null
try {
    $cdisk = (Get-Partition -DriveLetter "$env:SystemDrive"[0] -ErrorAction Stop).DiskNumber
    $esp = @(Get-Partition -DiskNumber $cdisk -ErrorAction Stop | Where-Object { $_.GptType -eq '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}' })
    if ($esp.Count -eq 1) { $root = @($esp[0].AccessPaths | Where-Object { $_ -like '\\?\Volume*' })[0]; if ($root) { $mk = Join-Path $root 'q2q\ipa-pil.once' } }
} catch { }
if (-not $mk) { Say 'data marker: ESP not identified, not checked (the switch goes on)' }
elseif (Test-Path -LiteralPath $mk) { Say 'data marker: present (mobile data ready for the next Windows boot)' }
else {
    $t0 = Up
    while (-not (Test-Path -LiteralPath $mk) -and ((Up) - $t0) -lt 90) {
        $st = (Get-ScheduledTask -TaskPath '\q2q\' -TaskName 'DataUp' -ErrorAction SilentlyContinue).State
        if ("$st" -ne 'Running') { break }
        if (((Up) - $t0) -lt 1) { Say 'data marker: not yet armed, the data service is still starting; waiting (at most 90 s)' }
        Start-Sleep -Seconds 2
    }
    if (Test-Path -LiteralPath $mk) { Say ('data marker: armed by the data service after ' + [math]::Round((Up) - $t0) + ' s') }
    else {
        $rr = Join-Path $dual 'rearm-data-marker.ps1'
        if (Test-Path -LiteralPath $rr) { $o = (& powershell.exe -NoProfile -ExecutionPolicy Bypass -File $rr 2>&1 | Out-String) -replace '\s+', ' '; Say ('data marker: rearm-data-marker.ps1: ' + $o.Trim()) }
        Say ('data marker: present now=' + (Test-Path -LiteralPath $mk) + ' (if False, the next Windows boot has no mobile data until "Rearmar datos moviles")')
    }
}
# ---- the switch (all write guards are in the tool) ----
Set-Location -LiteralPath $dual
$o = (& $exe --identify 2>&1 | Out-String).Trim(); $c = $LASTEXITCODE
Say ("identify exit $c " + ($o -replace '\s+', ' '))
if ($c -ne 0) { Fail 'identify refused; nothing written' }
Say 'writing the Android boot (backup, exact-size write, one readback), then restart'
$o = (& $exe --image $img --sha256 $wantImg --yes --reboot 2>&1 | Out-String).Trim(); $c = $LASTEXITCODE
Say ("switch exit $c " + ($o -replace '\s+', ' '))
if ($c -ne 0) { Fail 'the switch tool refused or failed; read the line above' }
Say 'restart requested: Android starts in 2-3 minutes'
exit 0
