# Install-Q2qOffline.ps1 - q2q driver pack, OFFLINE half. Part of build/q2q-driverpack-<stamp>/ (scripts/build_q2q_driverpack.py).
#
# Stages the pack into a Windows ARM64 image that is NOT running: the phone's Windows partition seen from a PC (TWRP mass storage),
# or a WIM mounted into a folder. It never services the running OS.
#
#   Install-Q2qOffline.ps1 -TargetRoot <root of the offline Windows volume or mount folder> [-EspRoot <root of the phone ESP>]
#                          [-BspRoot <src\windows_oem_samsung_q2q>] [-UseDism] [-DryRun]
#
# What it does (file copy only, unless a switch below says otherwise):
#   1. guards: the target is an offline ARM64 Windows, not this PC's Windows (see Test-Target);
#   2. copies the whole pack to <target>\Windows\Q2qSetup\pack (the first-boot half installs the drivers from there with pnputil);
#   3. copies payload\root\* to the target root (service folders, firmware, dual-boot folder, desktop files), hash-verified;
#   4. writes <target>\Windows\Setup\Scripts\SetupComplete.cmd so Windows runs Q2qFirstBoot.ps1 as SYSTEM after OOBE;
#   5. -EspRoot: copies payload\esp\* to the ESP (never overwrites a different file) and sets the BCD values the port needs in the
#      store <EspRoot>\EFI\Microsoft\Boot\BCD (testsigning, nointegritychecks, recoveryenabled, bootstatuspolicy, badmemorylist);
#   6. -UseDism -BspRoot: also adds the pack's driver packages (and the BSP ones, minus bsp\exclude.txt) with DISM /Image /Add-Driver.
#      Optional: host DISM could not service build 26220 on this project (error 87), so the default path does not need it.
# It does not touch the registry of the target. It never writes outside -TargetRoot and -EspRoot.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string]$TargetRoot,
    [string]$EspRoot = '',
    [string]$BspRoot = '',
    [switch]$UseDism,
    [switch]$DryRun
)
$ErrorActionPreference = 'Stop'
$Pack = Split-Path -Parent $PSCommandPath
$script:log = New-Object System.Collections.Generic.List[string]
function Say($t) { $script:log.Add($t); Write-Output $t }
function Fail($t, [int]$code = 2) { Say "REFUSED: $t"; exit $code }
function Sha($p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash }

function Test-Target([string]$root) {
    # Returns $null when the target is acceptable, otherwise the reason. No writes.
    if (-not (Test-Path -LiteralPath $root -PathType Container)) { return "target '$root' is not a folder" }
    $full = (Resolve-Path -LiteralPath $root).ProviderPath.TrimEnd('\')
    $tw = Join-Path $full 'Windows'
    $live = $env:SystemRoot.TrimEnd('\')
    if ($tw -ieq $live -or ($full + '\') -ieq ($env:SystemDrive + '\')) { return 'the target is the running Windows of this PC' }
    if (-not (Test-Path -LiteralPath (Join-Path $tw 'System32\config\SYSTEM'))) { return 'no Windows\System32\config\SYSTEM under the target: not a Windows image' }
    try {
        # same directory under another name (junction, subst, volume path)?
        $a = (Get-Item -LiteralPath $tw -Force -ErrorAction Stop); $b = (Get-Item -LiteralPath $live -Force)
        if ($a.LinkType -and $a.Target -and (@($a.Target) -contains $live)) { return 'the target Windows folder is a link to the running Windows' }
        # A WIM mounted into a folder of the system volume is fine; the live hive itself is caught by the lock test below.
    } catch { return "target Windows folder not readable: $($_.Exception.Message)" }
    $hive = Join-Path $tw 'System32\config\SYSTEM'
    if (-not (Test-Path -LiteralPath $hive)) { return 'no Windows\System32\config\SYSTEM under the target: not a Windows image' }
    try { $fs = [IO.File]::Open($hive, 'Open', 'Read', 'None'); $fs.Close() } catch { return 'the SYSTEM hive of the target is in use: that Windows is running (or loaded elsewhere)' }
    $kernel = Join-Path $tw 'System32\ntoskrnl.exe'
    if (-not (Test-Path -LiteralPath $kernel)) { return 'no ntoskrnl.exe under the target' }
    $fs = [IO.File]::OpenRead($kernel); try {
        $br = New-Object IO.BinaryReader($fs); $fs.Position = 0x3c; $pe = $br.ReadInt32(); $fs.Position = $pe + 4; $machine = $br.ReadUInt16()
    } finally { $fs.Close() }
    if ($machine -ne 0xAA64) { return ('the target kernel is not ARM64 (machine 0x{0:X4})' -f $machine) }
    return $null
}

function Copy-Verified([string]$src, [string]$dst, [switch]$NoOverwriteDifferent) {
    if (Test-Path -LiteralPath $dst) {
        if ((Sha $dst) -eq (Sha $src)) { return 'same' }
        if ($NoOverwriteDifferent) { throw "refusing to replace a different existing file: $dst" }
    }
    if ($DryRun) { return 'would-copy' }
    $dir = Split-Path -Parent $dst
    if (-not (Test-Path -LiteralPath $dir)) { New-Item -ItemType Directory -Force -Path $dir | Out-Null }
    Copy-Item -LiteralPath $src -Destination $dst -Force
    if ((Sha $dst) -ne (Sha $src)) { throw "copy not verified: $dst" }
    return 'copied'
}

function Copy-Tree([string]$from, [string]$to, [switch]$NoOverwriteDifferent) {
    $n = 0
    if (-not (Test-Path -LiteralPath $from)) { return 0 }
    $base = (Resolve-Path -LiteralPath $from).ProviderPath.TrimEnd('\')
    foreach ($f in Get-ChildItem -LiteralPath $base -Recurse -File -Force) {
        $rel = $f.FullName.Substring($base.Length + 1)
        $r = Copy-Verified $f.FullName (Join-Path $to $rel) -NoOverwriteDifferent:$NoOverwriteDifferent
        if ($r -ne 'same') { $n++ }
    }
    return $n
}

# ---- 0. the pack itself ----
$packJson = Join-Path $Pack 'pack.json'
if (-not (Test-Path -LiteralPath $packJson)) { Fail 'pack.json not found next to this script: run it from the driver pack folder' 3 }
$meta = Get-Content -LiteralPath $packJson -Raw | ConvertFrom-Json
Say "q2q driver pack $($meta.stamp) -> target '$TargetRoot' (dry run: $([bool]$DryRun))"
$bad = 0
foreach ($line in Get-Content -LiteralPath (Join-Path $Pack 'MANIFEST.sha256')) {
    if ($line -match '^([0-9a-f]{64})  (.+)$') {
        $p = Join-Path $Pack $matches[2]
        if (-not (Test-Path -LiteralPath $p) -or (Sha $p) -ne $matches[1].ToUpper()) { Say "pack file differs from the manifest: $($matches[2])"; $bad++ }
    }
}
if ($bad) { Fail "$bad pack files differ from MANIFEST.sha256: nothing written" 4 }
Say 'pack files match MANIFEST.sha256'

# ---- 1. guards ----
$why = Test-Target $TargetRoot
if ($why) { Fail $why 10 }
$T = (Resolve-Path -LiteralPath $TargetRoot).ProviderPath.TrimEnd('\')
Say "target accepted: offline ARM64 Windows at $T"
if ($EspRoot) {
    if (-not (Test-Path -LiteralPath (Join-Path $EspRoot 'EFI\Microsoft\Boot\BCD'))) { Fail "no EFI\Microsoft\Boot\BCD under -EspRoot '$EspRoot'" 11 }
    $E = (Resolve-Path -LiteralPath $EspRoot).ProviderPath.TrimEnd('\')
    $hostEsp = $null
    try { $hostEsp = (Get-Partition -ErrorAction Stop | Where-Object { $_.GptType -eq '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}' -and $_.DiskNumber -eq (Get-Partition -DriveLetter $env:SystemDrive[0]).DiskNumber }) } catch { }
    foreach ($hp in @($hostEsp)) { foreach ($ap in @($hp.AccessPaths)) { if ($ap -and ($ap.TrimEnd('\') -ieq $E)) { Fail 'the -EspRoot is the ESP of this PC' 12 } } }
    try { if ((Get-Volume -FilePath $E -ErrorAction Stop).UniqueId -eq (Get-Volume -FilePath $env:SystemRoot).UniqueId) { Fail 'the -EspRoot is on the system volume of this PC' 12 } } catch { }
    Say "ESP accepted: $E"
}
$admin = ([Security.Principal.WindowsPrincipal][Security.Principal.WindowsIdentity]::GetCurrent()).IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
if (-not $admin -and -not $DryRun) { Fail 'run elevated (the target Windows folder is not writable otherwise), or use -DryRun' 13 }

# ---- 2. pack -> <target>\Windows\Q2qSetup\pack ----
$setup = Join-Path $T 'Windows\Q2qSetup'
$n = Copy-Tree $Pack (Join-Path $setup 'pack')
Say "pack staged in Windows\Q2qSetup\pack ($n files written)"

# ---- 3. payload\root -> target root ----
$n = Copy-Tree (Join-Path $Pack 'payload\root') $T
Say "payload\root copied to the target ($n files written)"

# ---- 4. first-boot entry: SetupComplete.cmd ----
$sc = Join-Path $T 'Windows\Setup\Scripts\SetupComplete.cmd'
# Bypass only for this launcher: the project test certificate is not trusted yet at that point. Q2qFirstBoot.ps1 imports it and then
# requires a Valid Authenticode signature on every script it registers.
$lineCmd = 'powershell.exe -NoProfile -NonInteractive -ExecutionPolicy Bypass -File "%WINDIR%\Q2qSetup\pack\firstboot\Q2qFirstBoot.ps1" -Auto'
$cur = if (Test-Path -LiteralPath $sc) { Get-Content -LiteralPath $sc -Raw } else { '' }
if ($cur -notmatch [regex]::Escape('Q2qFirstBoot.ps1')) {
    if (-not $DryRun) {
        New-Item -ItemType Directory -Force -Path (Split-Path -Parent $sc) | Out-Null
        $text = $cur; if ($text -and -not $text.EndsWith("`r`n")) { $text += "`r`n" }
        $text += "rem q2q driver pack $($meta.stamp): first-boot half (drivers, services, tasks)`r`n$lineCmd`r`n"
        [IO.File]::WriteAllText($sc, $text, (New-Object Text.ASCIIEncoding))
    }
    Say 'SetupComplete.cmd written (Q2qFirstBoot.ps1 runs as SYSTEM after OOBE)'
} else { Say 'SetupComplete.cmd already calls Q2qFirstBoot.ps1' }

# ---- 5. ESP ----
if ($EspRoot) {
    $n = Copy-Tree (Join-Path $Pack 'payload\esp') $E -NoOverwriteDifferent
    Say "payload\esp copied to the ESP ($n files written)"
    $store = Join-Path $E 'EFI\Microsoft\Boot\BCD'
    if ($DryRun) { Say "would set BCD values in $store" }
    else {
        . (Join-Path $Pack 'firstboot\Q2qBcd.ps1')
        foreach ($r in (Set-Q2qBcd -StoreFile $store -PfnRanges $meta.bcd.badmemory_pfn_ranges)) { Say "bcd: $r" }
    }
} else { Say 'no -EspRoot: ESP files and BCD are left to the first-boot half (it sets the BCD of the running system) and to the manual step in docs/clean-install.md' }

# ---- 6. optional DISM ----
if ($UseDism) {
    if ($DryRun) { Say 'would run DISM /Image /Add-Driver for the pack (and the BSP with -BspRoot)' }
    else {
        $dism = Join-Path $env:SystemRoot 'System32\Dism.exe'
        if ($BspRoot) {
            $ex = @(Get-Content -LiteralPath (Join-Path $Pack 'bsp\exclude.txt') | Where-Object { $_ -and $_ -notmatch '^#' } | ForEach-Object { $_.Trim().ToLower() })
            foreach ($inf in Get-ChildItem -LiteralPath $BspRoot -Recurse -Filter *.inf) {
                if ($ex -contains $inf.Name.ToLower()) { Say "BSP skip $($inf.Name)"; continue }
                & $dism "/Image:$T" /Add-Driver "/Driver:$($inf.FullName)" /ForceUnsigned | Out-Null
                Say "BSP $($inf.Name) dism exit $LASTEXITCODE"
            }
        }
        & $dism "/Image:$T" /Add-Driver "/Driver:$(Join-Path $Pack 'drivers')" /Recurse /ForceUnsigned | Out-Null
        Say "pack drivers dism exit $LASTEXITCODE (0 = added; the first-boot half still runs and installs whatever is missing)"
    }
}
if (-not $DryRun) { [IO.File]::WriteAllLines((Join-Path $setup 'offline-install.log'), $script:log) }
Say 'OFFLINE HALF DONE. Next: boot the phone with the pack UEFI; Q2qFirstBoot.ps1 runs after OOBE and restarts Windows once.'
exit 0

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCCLnkBDOoQ2yi1l
# e5868XneL66UWMYsM/D29vMKklSnj6CCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCABjuFb6UtZM18E0p/ltiVUn/GnWQhS04uhpzlB2iBiHDANBgkqhkiG
# 9w0BAQEFAASCAYB7sQ8aWMuLiztmmyWataxM+G/UMplH0SEQq/vzyhEfMIiGX6AH
# mNtUGtojmZVAsUvwowmtBXGD0QiuqloNhRldXH0+CO8PHSIPBTS3GpoBynA3jiff
# MOx+bwIq//3Jwhz9F0TQIinGTgJLPpLnPyymUM3rc1STd4N+NpWO+IyPP8mh1zPc
# npYfb/aWIntQ44iXvEy0LHzRzzJNYseV5Znsb3NqHzZ8sHJ8/KjiQ0D4zdF4k5G2
# 7cqXh5VejTAvQIF47gDbRgy/QC6GidTvTjJeDHuRCt6JBvIuDZ9GpohCxuk0khmX
# CVkcFyZce1lxdXtGAu5j2KhNewih92wLhFwWWGyysPnyCN3CxdZcFQb5zmf3NQFh
# RVgeFUyQU4EMTfHgj1NG1wQu3O0ScjKCzXYIXST01i4RPp8B2vraAAdjEpGUcb14
# RhNZf4o4iUfBsOqMXs7SMkwx9mZQfgnoj+9h5uPfH+Q7oua7F/CeBeXXN9e+XFKs
# d08KA9/31afEuKk=
# SIG # End signature block
