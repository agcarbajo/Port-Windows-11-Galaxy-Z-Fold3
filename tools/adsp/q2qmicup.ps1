# q2qmicup (2026-12-07): persistent microphone bring-up for Windows on the Galaxy Z Fold3 (SM-F926B, q2q). Runs at every boot as SYSTEM
# (scheduled task q2q\MicUp, ONSTART) from C:\Windows\Q2qMicUp. It is the bring-up of the trials ap17 / ap18b / am1 / am2, same order and
# same children (hashes pinned):
#   1. the q2qmic device (Root\Q2qMic) is disabled first, so no capture session can try the ADSP before it is up;
#   2. waits for the sensors bring-up (SCSS QCOM1A1F OK and up > 60 s), so the two subsystem loads never overlap (max 150 s);
#   3. adsp-arm-c6.ps1: guards (ADSP node ACPI\QCOM1A1B with problem 31, image 134e8064 and RADS e13fff86 = BSP PEP file + the pm8350c
#      L12 1.8 V vote that powers the microphones, PIL 0x85200000 / 0x3000000, no Windows RAM in that range), volatile subsystem keys,
#      one pnputil /restart-device of the ADSP node, cleanup of the volatile keys;
#   4. when \Device\SUBSYS_ADSP is up, the q2qmic device is enabled again.
# Requires the UEFI with SSDT Q2QADSP (ad3) and the offline PIL values; without the node it stops before doing anything.
# Kill switch: C:\Windows\Q2qMicUp\disabled. Nothing is done when the dual-boot agent has a switch-to-Android request or when a trial
# hook that carries its own adsp-arm*.ps1 is armed (it arms the ADSP itself); observe-only hooks (dataup-observe* without it) are fine. Log: C:\Windows\Q2qMicUp\log\micup.log (256 KiB
# rotation); the arming output of the boot in armout\ (previous boot kept as armout.prev).
param([string]$Root = "$env:windir\Q2qMicUp")
$ErrorActionPreference = 'Continue'
$logDir = Join-Path $Root 'log'
$log = Join-Path $logDir 'micup.log'
function Up { [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) }
function Note($t) {
    try {
        if (-not (Test-Path -LiteralPath $logDir)) { New-Item -ItemType Directory -Force $logDir | Out-Null }
        if ((Test-Path -LiteralPath $log) -and (Get-Item -LiteralPath $log).Length -gt 262144) {
            $l1 = Join-Path $logDir 'micup.1.log'
            if (Test-Path -LiteralPath $l1) { Remove-Item -LiteralPath $l1 -Force }
            Rename-Item -LiteralPath $log -NewName 'micup.1.log'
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
Note "start q2qmicup boot=$bootKey"
function MicDev { @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.HardwareID -contains 'Root\Q2qMic' }) }
function MicSet($verb) {
    foreach ($d in MicDev) { Note ("q2qmic $verb $($d.InstanceId) (was $($d.Status)): " + ((& pnputil.exe "/$verb-device" "$($d.InstanceId)" 2>&1 | Out-String) -replace '\s+', ' ')) }
}
MicSet 'disable'
try {
    $cdisk = (Get-Partition -DriveLetter C -ErrorAction Stop).DiskNumber
    $esp = @(Get-Partition -DiskNumber $cdisk -ErrorAction Stop | Where-Object { $_.GptType -eq '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}' })
} catch { $esp = @() }
if ($esp.Count -ne 1 -or $esp[0].PartitionNumber -ne 37) { Stop-Up 'ESP not identified' }
$espRoot = @($esp[0].AccessPaths | Where-Object { $_ -like '\\?\Volume*' })[0]
if ($espRoot -and (Test-Path -LiteralPath (Join-Path $espRoot 'q2q\switch-to-android.once'))) { Stop-Up 'switch-to-Android request present: the dual-boot agent owns this boot' }
$armedTxt = "$env:windir\Q2qTrialHook\armed.txt"
if (Test-Path -LiteralPath $armedTxt) {
    $an = (Get-Content -LiteralPath $armedTxt -Raw).Trim(); $sj = "$env:windir\Q2qTrialHook\$an\started.jsonl"
    $armsAdsp = @(Get-ChildItem -LiteralPath "$env:windir\Q2qTrialHook\$an" -Filter 'adsp-arm*.ps1' -ErrorAction SilentlyContinue).Count -gt 0
    if ($an -like 'dataup-observe*' -and -not $armsAdsp) { Note "observe-only hook $an (no ADSP arming in it): bring-up continues" }
    elseif (-not (Test-Path -LiteralPath $sj) -or ((Get-Item -LiteralPath $sj).LastWriteTime -gt $bootTime)) { Stop-Up "trial hook $an armed or running in this boot (it arms the ADSP itself)" }
}
$want = [ordered]@{
    'adsp-arm-c6.ps1' = '34E8DB45978E13108F1FEF8CEA2B12E77A3F508B8FC23B423A810AA1DB2456EF'
    'qcadsp8350.mbn' = '134E8064C19345F1C6CAA6B44E25A37223811EDD097DEC590BA84BBFFB5BFDFF'
    'RADS.bin' = 'E13FFF86470EA59F1C242599C2D303F8867BF3B45C41DA19EB408366EE1A37F0'
}
foreach ($n in $want.Keys) {
    $f = Join-Path $Root $n; $h = if (Test-Path -LiteralPath $f) { (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash } else { 'missing' }
    if ($h -ne $want[$n]) { Stop-Up "$n hash $($h.Substring(0, [math]::Min(8, $h.Length)))" }
}
if (-not (Get-PnpDevice -PresentOnly -ErrorAction SilentlyContinue | Where-Object { $_.InstanceId -like 'ACPI\QCOM1A1B\*' })) { Stop-Up 'no ADSP node (UEFI without SSDT Q2QADSP)' }
$t0 = Up
while (((Up) - $t0) -lt 150) {
    $sc = Get-CimInstance Win32_PnPEntity -Filter "PNPDeviceID LIKE 'ACPI\\QCOM1A1F%'" -ErrorAction SilentlyContinue
    if ($sc -and $sc.ConfigManagerErrorCode -eq 0 -and (Up) -gt 60) { break }
    Start-Sleep -Seconds 3
}
Note ('sensors wait done at up ' + (Up))
Start-Sleep -Seconds 15
$ao = Join-Path $Root 'armout'
if (Test-Path -LiteralPath $ao) { if (Test-Path -LiteralPath "$ao.prev") { Remove-Item -LiteralPath "$ao.prev" -Recurse -Force }; Rename-Item -LiteralPath $ao -NewName 'armout.prev' }
$p = Start-Process -FilePath (Get-Process -Id $PID).Path -ArgumentList @('-NoProfile', '-NonInteractive', '-ExecutionPolicy', 'Bypass', '-File', "`"$(Join-Path $Root 'adsp-arm-c6.ps1')`"", '-OutDir', "`"$ao`"") -NoNewWindow -PassThru
$t1 = Up; while (-not $p.HasExited -and ((Up) - $t1) -lt 150) { Start-Sleep -Milliseconds 500 }
$arm = Get-Content -LiteralPath (Join-Path $ao 'adsp-arm.txt') -ErrorAction SilentlyContinue
Note ('adsp-arm exited=' + $p.HasExited + ': ' + ((@($arm | Where-Object { $_ -match 'GUARD|armed|sample \+60|pnputil|cleanup: Desktop' }) | ForEach-Object { $_.Substring([math]::Min(33, $_.Length)) }) -join ' | '))
Add-Type -TypeDefinition 'using System; using System.Runtime.InteropServices; public static class Q2qMicDd { [DllImport("kernel32.dll", CharSet = CharSet.Unicode)] public static extern uint QueryDosDevice(string n, System.Text.StringBuilder t, int m); }'
$sb = New-Object System.Text.StringBuilder 512
if ([Q2qMicDd]::QueryDosDevice('SUBSYS_ADSP', $sb, 512) -gt 0) {
    MicSet 'enable'
    Start-Sleep -Seconds 3
    $res = 'ok: ADSP up, ' + ((MicDev | ForEach-Object { $_.InstanceId + ' ' + $_.Status }) -join ' ; ')
} else { $res = 'ADSP not up (SUBSYS_ADSP absent): q2qmic left disabled' }
Note "done ($res)"
try { Set-Content -LiteralPath (Join-Path $Root 'state\last-result.txt') -Value ("$(Get-Date -Format o) $res") } catch { }
