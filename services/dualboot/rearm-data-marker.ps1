# rearm-data-marker.ps1 (2026-11-26, PREPARED, not run on the phone yet): manual re-arm of the one-shot UEFI marker
# ESP:\q2q\ipa-pil.once for the persistent mobile-data path, from the phone's own Windows (run as administrator).
# Use it only when data stopped after a modem failure (q2qdataup.ps1 does not re-arm after a failure: fail-safe) or after
# booting Windows with a UEFI that does not consume it the same way. The next boot with UEFI 0bf3453a (or ffb541c6) loads
# PAS 15 in UEFI again and q2q\DataUp retries the bring-up once.
# Guards: running Windows on the C: volume labelled WINQ2Q, SMBIOS Samsung / Galaxy Z Fold3, ESP = the only EFI-type partition
# on the disk of C:, number 37, offset 76563873792, size 536870912 (same identification as q2qdataup.ps1 and the dual-boot agent),
# and no switch-to-Android request pending. Only ESP:\q2q\ipa-pil.once is created (content "q2q-ipa-pil"), never overwritten;
# it is read back once. Nothing else is written. Undo: delete that one file.
# v2 (2026-11-27, early leave robustness): it also repairs the IPA node's disabled-at-boot flag (ConfigFlags bit 0) when a boot
# that ended in the middle of the IPA enable left it clear (then q2qdataup stops at "IPA not held disabled at boot"). An
# administrator cannot write the Enum key, so the repair is  pnputil /disable-device  on that one node (it sets the flag and
# stops the IPA of this boot, which has no data anyway). Only when the flag is clear and the q2q\DataUp task is not running.
# If it cannot be repaired here, q2qdataup (switcharm) repairs it at the next start and data returns one restart later.
# port1 (2026-11-28, docs/clean-install.md 9.3): the volume label test is gone and the ESP is the one EFI system partition of
# the system disk ($env:SystemDrive), as in q2qdataup port1; the SMBIOS test stays.
$ErrorActionPreference = 'Stop'
function Fail($t) { Write-Host "REFUSED: $t (nothing written)"; exit 1 }
$id = [Security.Principal.WindowsIdentity]::GetCurrent()
if (-not (New-Object Security.Principal.WindowsPrincipal($id)).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) { Fail 'run as administrator' }
$bios = Get-ItemProperty 'HKLM:\HARDWARE\DESCRIPTION\System\BIOS'
if ($bios.SystemManufacturer -ne 'Samsung' -or $bios.SystemProductName -ne 'Galaxy Z Fold3') { Fail "SMBIOS is '$($bios.SystemManufacturer)' / '$($bios.SystemProductName)'" }
try {
    $cdisk = (Get-Partition -DriveLetter "$env:SystemDrive"[0]).DiskNumber
    $esp = @(Get-Partition -DiskNumber $cdisk | Where-Object { $_.GptType -eq '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}' })
} catch { $esp = @() }
if ($esp.Count -ne 1) { Fail "ESP not identified (count $($esp.Count))" }
$root = @($esp[0].AccessPaths | Where-Object { $_ -like '\\?\Volume*' })[0]
if (-not $root) { Fail 'ESP volume path not found' }
if (Test-Path -LiteralPath (Join-Path $root 'q2q\switch-to-android.once')) { Fail 'a switch-to-Android request is pending' }
$dir = Join-Path $root 'q2q'
if (-not (Test-Path -LiteralPath $dir)) { Fail 'ESP:\q2q missing (unexpected on this phone)' }
try {
    $ipa = @(Get-PnpDevice -ErrorAction Stop | Where-Object { $_.InstanceId -like 'ACPI\Q2QI1A6A*' })
    if ($ipa.Count -ne 1) { Write-Host "IPA flag: not checked (IPA instances=$($ipa.Count))" }
    else {
        $iid = $ipa[0].InstanceId
        $cf = [int](Get-ItemProperty -LiteralPath "HKLM:\SYSTEM\CurrentControlSet\Enum\$iid" -Name ConfigFlags -ErrorAction Stop).ConfigFlags
        if (($cf -band 1) -eq 1) { Write-Host 'IPA flag: ok (held disabled at boot)' }
        elseif ((Get-ScheduledTask -TaskPath '\q2q' -TaskName 'DataUp' -ErrorAction Stop).State -eq 'Running') { Write-Host 'IPA flag: clear, but the data service is still starting. Wait 3 minutes and run this again.' }
        else {
            $null = & pnputil.exe /disable-device "$iid" 2>&1
            $cf2 = [int](Get-ItemProperty -LiteralPath "HKLM:\SYSTEM\CurrentControlSet\Enum\$iid" -Name ConfigFlags -ErrorAction Stop).ConfigFlags
            if (($cf2 -band 1) -eq 1) { Write-Host 'IPA flag: REPAIRED (the IPA node is held disabled at boot again)' }
            else { Write-Host "IPA flag: NOT repaired here (ConfigFlags $cf2). The data service repairs it at the next start; data returns after a SECOND restart." }
        }
    }
} catch { Write-Host ('IPA flag: not checked (' + $_.Exception.GetType().Name + ')') }
$mk = Join-Path $dir 'ipa-pil.once'
if (Test-Path -LiteralPath $mk) { Write-Host "ALREADY armed: $((Get-Content -LiteralPath $mk -Raw).Trim())"; exit 0 }
$fs = [System.IO.File]::Open($mk, 'CreateNew', 'Write', 'None')
$b = [System.Text.Encoding]::ASCII.GetBytes("q2q-ipa-pil`n"); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close()
$back = [System.IO.File]::ReadAllText($mk)
if ($back -ne "q2q-ipa-pil`n") { Write-Host "MARKER READBACK MISMATCH: '$back'"; exit 2 }
Write-Host 'ARMED ESP:\q2q\ipa-pil.once (q2q-ipa-pil). Restart normally; mobile data comes up ~2 min after boot if the modem starts.'
