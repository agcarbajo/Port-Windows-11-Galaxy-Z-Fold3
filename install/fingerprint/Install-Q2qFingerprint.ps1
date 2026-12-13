# Install-Q2qFingerprint.ps1 (2026-12-13): the fingerprint / Windows Hello half of the q2q clean install, run by
# Q2qFirstBoot.ps1 as SYSTEM on the phone (step 5g). It reproduces the state proven on the device in dsi1b/dsi2/dsi2b:
#   1. the four TrustZone apps in Linux form (securefp, hwvault, authhat, skeymast; made from the user's OWN firmware with
#      scripts/q2q_mdt_linux.py, never shipped publicly) -> %windir%\System32\Q2qFp\;
#   2. QcTrEE_mdtlen (QcTrEE.sys with the Linux mdt_len load form) swapped into the QcTrEE driver store folder, only when that
#      folder holds the known BSP binary (active after the next restart);
#   3. QcTrEE configuration: AdditionalSecureServices of the ACPI\QCOM05DE device (securefp, hwvault, authhat, skeymast, the
#      lookup-only keymaster64; every other one Enabled 0) and the SPL listener OsServices\{9B73E85E-...} (0xB000);
#   4. q2qese (K250A raw I2C, ACPI\Q2QE0250 of the SSDT Q2QESE), q2qfp (Root\Q2QFP: WBDI driver + WinBio adapter) and q2qspss
#      (Root\Q2qSpss: SPU link, secure NVM, SPL listener) and the q2qspss ESP path (EspCrumbDir), so that q2qspss re-arms
#      \q2q\spss-pil.once after NVM READY;
#   5. the boot task \q2q\FpSecure (q2q_fptest secure: keymaster64 start-up + HwVault credentials 0/1/11 from the K250A).
# Read-only towards the secure element and RPMB: nothing here talks to TrustZone. A missing input is reported and skipped.
param([Parameter(Mandatory = $true)][string]$Dir, [Parameter(Mandatory = $true)][string]$Log)
$ErrorActionPreference = 'Continue'
function Note($t) { [System.IO.File]::AppendAllText($Log, ((Get-Date -Format o) + ' fingerprint: ' + $t + "`r`n")) }
function Sha($p) { if (Test-Path -LiteralPath $p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash } else { '' } }
$meta = Get-Content -Raw -LiteralPath (Join-Path $Dir 'fingerprint.json') | ConvertFrom-Json
$script:problems = 0
function Problem($t) { $script:problems++; Note ('PROBLEM ' + $t) }

# 1. TrustZone apps
$q2qfp = Join-Path $env:windir 'System32\Q2qFp'
$null = New-Item -ItemType Directory -Force -Path $q2qfp
foreach ($ta in $meta.tas) {
    $src = Join-Path $Dir ('ta\' + $ta.file)
    if (-not (Test-Path -LiteralPath $src)) { Problem "TA $($ta.file) not in the pack (per-unit firmware: make it with scripts/q2q_mdt_linux.py)"; continue }
    if ((Sha $src) -ne $ta.sha256.ToUpper()) { Note "TA $($ta.file) differs from the device-proven copy ($((Sha $src).Substring(0, 8)))" }
    Copy-Item -LiteralPath $src -Destination $q2qfp -Force
    Note "TA $($ta.file) -> $q2qfp ($((Sha (Join-Path $q2qfp $ta.file)).Substring(0, 8)))"
}

# 2. QcTrEE_mdtlen
$tree = @(Get-ChildItem -LiteralPath (Join-Path $env:windir 'System32\DriverStore\FileRepository') -Directory -Filter 'qctree*.inf_arm64_*' -ErrorAction SilentlyContinue | Where-Object { Test-Path (Join-Path $_.FullName 'QcTrEE.sys') })
if ($tree.Count -ne 1) { Problem "QcTrEE store folders: $($tree.Count)" }
else {
    $dst = Join-Path $tree[0].FullName 'QcTrEE.sys'; $h = Sha $dst
    if ($h -eq $meta.qctree.sha256_after.ToUpper()) { Note 'QcTrEE.sys already QcTrEE_mdtlen' }
    elseif ($h -ne $meta.qctree.sha256_before.ToUpper()) { Problem "QcTrEE.sys in $($tree[0].Name) is $($h.Substring(0, 8)), not the BSP binary: left alone" }
    else {
        Copy-Item -LiteralPath $dst -Destination ($dst + '.bsp') -Force
        try { Copy-Item -LiteralPath (Join-Path $Dir 'QcTrEE.sys') -Destination $dst -Force -ErrorAction Stop } catch { Problem ('QcTrEE.sys copy: ' + $_.Exception.Message) }
        if ((Sha $dst) -eq $meta.qctree.sha256_after.ToUpper()) { Note 'QcTrEE.sys -> QcTrEE_mdtlen (active after the next restart; BSP copy QcTrEE.sys.bsp)' } else { Problem 'QcTrEE_mdtlen swap not verified' }
    }
}

# 3. QcTrEE configuration
$dev = @(Get-ChildItem 'HKLM:\SYSTEM\CurrentControlSet\Enum\ACPI\QCOM05DE' -ErrorAction SilentlyContinue)
if ($dev.Count -ne 1) { Problem "ACPI\QCOM05DE instances: $($dev.Count)" }
else {
    $ass = Join-Path $dev[0].PSPath 'Device Parameters\AdditionalSecureServices'
    $null = New-Item -Path $ass -Force
    $ours = @($meta.services | ForEach-Object { $_.guid.ToUpper() })
    foreach ($k in @(Get-ChildItem -Path $ass -ErrorAction SilentlyContinue)) {
        if ($ours -notcontains $k.PSChildName.ToUpper() -and (Get-ItemProperty -Path $k.PSPath).Enabled -ne 0) { Set-ItemProperty -Path $k.PSPath -Name Enabled -Value 0 -Type DWord; Note "secure service $($k.PSChildName) set to Enabled 0" }
    }
    foreach ($s in $meta.services) {
        $kp = Join-Path $ass $s.guid
        $null = New-Item -Path $kp -Force
        foreach ($n in 'Enabled', 'SecureApp', 'LoadApp', 'MajorVersion', 'MinorVersion') { Set-ItemProperty -Path $kp -Name $n -Value ([int]$s.$n) -Type DWord }
        Set-ItemProperty -Path $kp -Name AppName -Value $s.AppName -Type String
        Set-ItemProperty -Path $kp -Name FileName -Value ([Environment]::ExpandEnvironmentVariables($s.FileName)) -Type String
        Set-ItemProperty -Path $kp -Name OSDependencies -Value ([string[]]$meta.os_dependencies) -Type MultiString
        Note "secure service $($s.guid) $($s.AppName) LoadApp $($s.LoadApp)"
    }
}
$os = 'HKLM:\SYSTEM\CurrentControlSet\Services\QcTrEE\Parameters\OsServices\{9B73E85E-CA62-4CCE-A9BB-016E362D7F18}'
$null = New-Item -Path $os -Force
Set-ItemProperty -Path $os -Name ListenerId -Value 0xB000 -Type DWord
Set-ItemProperty -Path $os -Name BufferSize -Value 0x1000 -Type DWord
Note 'QcTrEE OsServices SPL listener 0xB000 / 0x1000'

# 4. drivers
$o = (& pnputil.exe /add-driver (Join-Path $Dir 'q2qese\q2qese.inf') /install 2>&1 | Out-String) -replace '\s+', ' '
Note "pnputil q2qese: exit $LASTEXITCODE $($o.Substring(0, [math]::Min(200, $o.Length)))"
Add-Type -TypeDefinition @'
using System;
using System.Runtime.InteropServices;
public static class Q2qRootDev {
    [StructLayout(LayoutKind.Sequential)] public struct SP_DEVINFO_DATA { public int cbSize; public Guid ClassGuid; public int DevInst; public IntPtr Reserved; }
    [DllImport("setupapi.dll", SetLastError = true)] static extern IntPtr SetupDiCreateDeviceInfoList(ref Guid cls, IntPtr hwnd);
    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool SetupDiCreateDeviceInfoW(IntPtr set, string name, ref Guid cls, string desc, IntPtr hwnd, int flags, ref SP_DEVINFO_DATA d);
    [DllImport("setupapi.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool SetupDiSetDeviceRegistryPropertyW(IntPtr set, ref SP_DEVINFO_DATA d, int prop, byte[] buf, int size);
    [DllImport("setupapi.dll", SetLastError = true)] static extern bool SetupDiCallClassInstaller(int fn, IntPtr set, ref SP_DEVINFO_DATA d);
    [DllImport("setupapi.dll", SetLastError = true)] static extern bool SetupDiDestroyDeviceInfoList(IntPtr set);
    [DllImport("newdev.dll", SetLastError = true, CharSet = CharSet.Unicode)] static extern bool UpdateDriverForPlugAndPlayDevicesW(IntPtr hwnd, string hwid, string inf, int flags, out bool reboot);
    public static string Create(string hwid, string cls, string clsName, string inf) {
        Guid g = new Guid(cls);
        IntPtr set = SetupDiCreateDeviceInfoList(ref g, IntPtr.Zero);
        if (set == new IntPtr(-1)) return "list error " + Marshal.GetLastWin32Error();
        try {
            SP_DEVINFO_DATA d = new SP_DEVINFO_DATA(); d.cbSize = Marshal.SizeOf(d);
            if (!SetupDiCreateDeviceInfoW(set, clsName, ref g, null, IntPtr.Zero, 1, ref d)) return "create error " + Marshal.GetLastWin32Error();
            byte[] ids = System.Text.Encoding.Unicode.GetBytes(hwid + "\0\0");
            if (!SetupDiSetDeviceRegistryPropertyW(set, ref d, 1, ids, ids.Length)) return "hwid error " + Marshal.GetLastWin32Error();
            if (!SetupDiCallClassInstaller(0x19, set, ref d)) return "register error " + Marshal.GetLastWin32Error();
        } finally { SetupDiDestroyDeviceInfoList(set); }
        return Update(hwid, inf);
    }
    public static string Update(string hwid, string inf) {
        bool reboot;
        if (!UpdateDriverForPlugAndPlayDevicesW(IntPtr.Zero, hwid, inf, 1, out reboot)) return "update error " + Marshal.GetLastWin32Error();
        return "ok reboot=" + reboot;
    }
}
'@
foreach ($r in @(@{ hwid = 'Root\Q2QFP'; cls = '53D29EF7-377C-4D14-864B-EB3A85769359'; name = 'Biometric'; inf = 'q2qfp\q2qfp.inf' },
                 @{ hwid = 'Root\Q2qSpss'; cls = '4D36E97D-E325-11CE-BFC1-08002BE10318'; name = 'System'; inf = 'q2qspss\q2qspss.inf' })) {
    $inf = Join-Path $Dir $r.inf
    if ($r.hwid -eq 'Root\Q2qSpss') {
        # q2qspss reads EspCrumbDir when it starts: the ESP volume path first
        $esp = @(Get-Partition -ErrorAction SilentlyContinue | Where-Object { $_.GptType -eq '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}' -and $_.DiskNumber -eq (Get-Partition -DriveLetter ($env:SystemDrive.Trim(':'))).DiskNumber })
        if ($esp.Count -eq 1) {
            $vol = ($esp[0].AccessPaths | Where-Object { $_ -like '\\?\Volume*' } | Select-Object -First 1)
            $k = 'HKLM:\SYSTEM\CurrentControlSet\Services\Q2qSpss\Parameters'; $null = New-Item -Path $k -Force
            Set-ItemProperty -Path $k -Name EspCrumbDir -Value ('\??\' + $vol.Substring(4)) -Type String
            Note "Q2qSpss EspCrumbDir \??\$($vol.Substring(4))"
        } else { Problem "ESP of the system disk: $($esp.Count) found; q2qspss cannot re-arm spss-pil.once" }
    }
    $ex = @(Get-PnpDevice -ErrorAction SilentlyContinue | Where-Object { $_.HardwareID -contains $r.hwid })
    $res = if ($ex.Count) { [Q2qRootDev]::Update($r.hwid, $inf) } else { [Q2qRootDev]::Create($r.hwid, $r.cls, $r.name, $inf) }
    Note "$($r.hwid): $(if ($ex.Count) { 'update' } else { 'create' }) $res"
    if ($res -notlike 'ok*') { Problem "$($r.hwid) not installed" }
}

# 4b. (2026-12-13, only when fingerprint.json says ess_off = true) security change: Enhanced Sign-in Security off, so that
#     Windows Hello can work without VBS isolation on this phone (no TPM, no VBS). Revert: delete the key and restart.
if ($meta.ess_off) {
    $ek = 'HKLM:\SYSTEM\CurrentControlSet\Control\DeviceGuard\Scenarios\SecureBiometrics'
    $null = New-Item -Path $ek -Force
    Set-ItemProperty -Path $ek -Name Enabled -Value 0 -Type DWord
    Note 'SECURITY CHANGE: DeviceGuard\Scenarios\SecureBiometrics Enabled = 0 (Enhanced Sign-in Security off; revert: delete the key)'
} else { Note 'Enhanced Sign-in Security left at the Windows default' }

# 4c. (2026-12-13) fast startup off: a Windows shut down with fast startup leaves NTFS 'metadata kept in Windows cache', and
#     TWRP (dual boot, WOA Helper) can then only mount Windows read-only. Revert: HiberbootEnabled = 1.
$pw = 'HKLM:\SYSTEM\CurrentControlSet\Control\Session Manager\Power'
Set-ItemProperty -Path $pw -Name HiberbootEnabled -Value 0 -Type DWord
Note 'fast startup off (Session Manager\Power HiberbootEnabled = 0)'

# 5. boot task \q2q\FpSecure
$fd = Join-Path $env:windir 'Q2qFpSecure'
$null = New-Item -ItemType Directory -Force -Path $fd
foreach ($n in 'q2q_fptest.exe', 'fpsecure.cmd') { Copy-Item -LiteralPath (Join-Path $Dir $n) -Destination $fd -Force; Note "FpSecure $n $((Sha (Join-Path $fd $n)).Substring(0, 8))" }
$o = (& schtasks.exe /Create /TN '\q2q\FpSecure' /XML (Join-Path $Dir 'task-FpSecure.xml') /F 2>&1 | Out-String) -replace '\s+', ' '
Note "schtasks \q2q\FpSecure: exit $LASTEXITCODE $o"
if ($LASTEXITCODE -ne 0) { Problem 'task \q2q\FpSecure not registered' }
Note "done, problems $($script:problems) (the SPU, the listener and Windows Hello start after the next restart)"
exit $script:problems
