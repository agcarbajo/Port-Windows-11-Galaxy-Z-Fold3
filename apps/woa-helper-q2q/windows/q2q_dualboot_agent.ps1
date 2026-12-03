# q2q dualboot agent (2026-11-24): Windows side of the autonomous Android <-> Windows switch on SM-F926B (q2q).
# Runs once per Windows boot as LocalSystem (scheduled task "q2q\DualbootAgent", ONSTART), or once from an installer
# hook. It does nothing unless Android (or TWRP) left the one-shot request file ESP:\q2q\switch-to-android.once whose
# content is exactly "q2q-switch-to-android". Then: delete the request (one shot, checked), make sure the
# Q2qRecoveryReturn service in use did not run in this boot (content snapshot, not timestamps: this phone's clock
# restarts at about the same time every boot), run q2q_switch_to_android --identify and, only if it returns 0, the
# switch (tool checks: SMBIOS, running Windows WINQ2Q, one UFS disk, boot by name+GUID+bounds, image hash, backup,
# ONE readback; normal restart). The outcome is written to C:\q2q-dualboot\agent-log.txt and ESP:\q2q\switch-result.txt
# (readable from Android/TWRP, vfat). The ESP is found by GPT type on the disk of C:, partition 37, exact offset/size.
$ErrorActionPreference = 'Continue'
$dual = 'C:\q2q-dualboot'
$log = Join-Path $dual 'agent-log.txt'
$stateFile = Join-Path $dual 'agent-state.txt'
$exe = Join-Path $dual 'q2q_switch_to_android-arm64.exe'
$img = Join-Path $dual 'magisk_patched-30700_yTFaX.img'
$wantImg = '2e6b41fdbef44939712c815d1f1ebb8255869a3c277ebdd6e058c4a837ec9081'
$wantExe = '2FB713BB17F4E4E264A386181D9DD21DC40BD7FAF58B3721FD0F9BDB62F1C91B'
function Up { [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) }
function Note($t) {
    $line = (Get-Date -Format o) + ' up ' + (Up) + ' ' + $t + "`r`n"
    try { $fs = [System.IO.File]::Open($log, 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close() } catch {}
}
$script:espRoot = $null
function Result($t) {
    Note $t
    if ($script:espRoot) {
        try {
            $p = Join-Path $script:espRoot 'q2q\switch-result.txt'
            $fs = [System.IO.File]::Open($p, 'Create', 'Write', 'None'); $b = [System.Text.Encoding]::ASCII.GetBytes((Get-Date -Format o) + ' ' + $t + "`n"); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close()
        } catch { Note ('result file write failed: ' + $_.Exception.Message) }
    }
}
function ReturnState {
    $rr = Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\Q2qRecoveryReturn' -ErrorAction SilentlyContinue
    if (-not $rr) { return 'no-return-service' }
    $dir = Split-Path -Parent (($rr.ImagePath -replace '"', '') -replace '%SystemRoot%', $env:windir)
    $parts = @($rr.ImagePath)
    foreach ($n in 'attempt.jsonl', 'gpu-ready.bin') {
        $f = Join-Path $dir $n
        $parts += $(if (Test-Path -LiteralPath $f) { $n + '=' + (Get-FileHash -LiteralPath $f -Algorithm SHA256).Hash } else { $n + '=none' })
    }
    return ($parts -join '|')
}
Note 'agent start'
while ((Up) -lt 40) { Start-Sleep -Seconds 1 }
$now = ReturnState
$saved = if (Test-Path -LiteralPath $stateFile) { (Get-Content -LiteralPath $stateFile -Raw).Trim() } else { '' }
Note "return state now=[$now] saved=[$saved]"
try {
    $cdisk = (Get-Partition -DriveLetter C -ErrorAction Stop).DiskNumber
    $esp = @(Get-Partition -DiskNumber $cdisk -ErrorAction Stop | Where-Object { $_.GptType -eq '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}' })
} catch { $esp = @() }
if ($esp.Count -ne 1 -or $esp[0].PartitionNumber -ne 37 -or $esp[0].Offset -ne 76563873792 -or $esp[0].Size -ne 536870912) {
    Note ('ESP not identified (count ' + $esp.Count + '); nothing done'); Set-Content -LiteralPath $stateFile -Value $now; exit 0
}
$script:espRoot = @($esp[0].AccessPaths | Where-Object { $_ -like '\\?\Volume*' })[0]
$req = Join-Path $script:espRoot 'q2q\switch-to-android.once'
if (-not (Test-Path -LiteralPath $req)) { Note 'no switch request'; Set-Content -LiteralPath $stateFile -Value $now; exit 0 }
$content = ''
try { $content = ([System.IO.File]::ReadAllText($req)).Trim() } catch {}
Remove-Item -LiteralPath $req -Force -ErrorAction SilentlyContinue
if (Test-Path -LiteralPath $req) { Result 'REFUSED request file could not be deleted; nothing written'; exit 0 }
Note "request consumed (content [$content])"
if ($content -ne 'q2q-switch-to-android') { Result 'REFUSED request content unexpected; nothing written'; Set-Content -LiteralPath $stateFile -Value $now; exit 0 }
# A return armed for THIS boot has a new ImagePath (every trial deploys its own folder) or had no attempt.jsonl at the
# previous agent run; a consumed one keeps its ImagePath and already had attempt.jsonl (its content may grow during the
# boot that consumed it, so the hash is logged but not compared).
$nowPath = ($now -split '\|')[0]; $savedPath = ($saved -split '\|')[0]
$savedHadAttempt = ($saved -split '\|' | Where-Object { $_ -like 'attempt.jsonl=*' -and $_ -ne 'attempt.jsonl=none' }).Count -eq 1
if ($now -ne 'no-return-service' -and ($nowPath -ne $savedPath -or -not $savedHadAttempt -or $now -like '*attempt.jsonl=none*')) { Result 'REFUSED the return service may be armed for this boot (new ImagePath, or no attempt at the previous agent run); nothing written'; Set-Content -LiteralPath $stateFile -Value $now; exit 0 }
$he = if (Test-Path -LiteralPath $exe) { (Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash } else { 'missing' }
$hi = if (Test-Path -LiteralPath $img) { (Get-FileHash -LiteralPath $img -Algorithm SHA256).Hash.ToLower() } else { 'missing' }
if ($he -ne $wantExe -or $hi -ne $wantImg) { Result "REFUSED tool or image hash ($he / $hi); nothing written"; exit 0 }
function RunTool($tag, [string[]]$toolArgs) {
    $o = Join-Path $dual "agent-$tag-stdout.txt"; $e = Join-Path $dual "agent-$tag-stderr.txt"
    $p = Start-Process -FilePath $exe -ArgumentList $toolArgs -WorkingDirectory $dual -RedirectStandardOutput $o -RedirectStandardError $e -NoNewWindow -PassThru -Wait
    $text = ((Get-Content -LiteralPath $o -ErrorAction SilentlyContinue) + (Get-Content -LiteralPath $e -ErrorAction SilentlyContinue)) -join ' | '
    Note ("$tag exit=" + $p.ExitCode + ' output: ' + $text)
    return @($p.ExitCode, $text)
}
$id = RunTool 'identify' @('--identify')
if ($id[0] -ne 0) { Result ('REFUSED identify exit ' + $id[0] + ': ' + $id[1]); exit 0 }
Result 'identify ok; switching to Android'
$sw = RunTool 'switch' @('--image', $img, '--sha256', $wantImg, '--yes', '--reboot')
Result ('switch exit ' + $sw[0] + ': ' + $sw[1])
