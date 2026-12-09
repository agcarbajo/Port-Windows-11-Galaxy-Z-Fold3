# q2qdataup (2026-11-26): persistent mobile-data bring-up for Windows on the Galaxy Z Fold3 (SM-F926B, q2q, IPA v4.9).
# Runs at every boot as SYSTEM (scheduled task q2q\DataUp, ONSTART) from C:\Windows\Q2qDataUp. It is the modem bring-up core of
# the trial hooks ipa86-ipa102 (same guards and the same order) WITHOUT their trial-only parts: no TWRP staging, no q2qwdog, no
# ETW/WPP/Diag/observer/probes, no timed restart, no reboot of any kind.
#
# Fail safe: every unexpected state stops the run and leaves the modem down. Nothing is retried in a boot. If the IPA was
# enabled and does not come up, it is disabled again. The next boot loads the IPA firmware (PAS 15) in UEFI only if this run
# re-armed ESP:\q2q\ipa-pil.once, and it does so only after IPA OK + AMSS OK for 60 s. So one failed boot leaves the following
# boots plain (no PAS 15 -> this script logs "not armed" and exits) until the marker is re-armed by hand from TWRP.
# Idempotent: one run per boot (state file keyed by the boot time); everything it writes for the modem is volatile (registry
# keys created volatile, lost at reboot) except the IPA node ConfigFlags, which it puts back to disabled (bit 0) after the
# enable, as the boot state the next run expects. Kill switch: C:\Windows\Q2qDataUp\disabled (the rollback writes it).
# It does nothing when the dual-boot agent has a switch-to-Android request or when a trial hook is armed and not consumed.
# Log: C:\Windows\Q2qDataUp\log\dataup.log, rotated at 256 KiB (dataup.1.log, dataup.2.log). States and counts only.
# 2026-11-27 rearm1 (user report: Android -> Windows on battery, restarted at up ~110 s, next boots without data): ONE variable,
# the marker re-arm policy. (a) EARLY re-arm right after "IPA OK" (up ~70 s) instead of only after "AMSS OK for 60 s" (up ~128 s),
# so a restart or shutdown during the modem start no longer leaves the next boot without data; any Stop-Up after the early re-arm
# (modem failure included) removes the marker again (the fail-safe is unchanged for real failures). Bounded: state\open.txt counts
# runs that re-armed early and never finished; from the 3rd in a row the early re-arm is skipped (back to the old rule).
# (b) RECOVERY: a data-UEFI boot without PAS 15 (marker consumed by a boot that never reached this service, e.g. a crash, or by
# the agent's switch-to-Android boot) re-arms the marker for the next boot if the last finished run was ok (or stopped only for
# the switch-to-Android request); at most once until a run finishes ok (state\recover.txt).
# 2026-11-27 switcharm (boot 431: "Switch to Android" at up ~61 s, before the early re-arm at up ~70 s; the UEFI had consumed the
# marker, nothing had re-armed it yet and the restart simply ended this task - no Stop-Up runs at a shutdown): ONE variable, the
# marker re-arm policy again.
# (a) the early re-arm moves from "IPA OK" (up ~60-70 s) to step 1, as soon as this boot's UEFI record shows PAS 15 loaded and
# authenticated (stage 9, up ~30 s): leaving Windows normally (switch, restart, shutdown) after that point leaves the marker
# armed. Every Stop-Up after it still removes the marker (guards, IPA, rmtfs, modem failure: the fail-safe is unchanged).
# (b) the switch-to-Android request boot (the agent's bounce boot, which starts nothing here) arms the marker when this boot
# loaded PAS 15; it is a finished run, so it is not counted in open.txt.
# (c) open.txt counts only unfinished early runs whose Windows session did NOT end with a clean shutdown or restart: the value
# HKLM\SYSTEM\CurrentControlSet\Control\Windows ShutdownTime (written by a clean shutdown/restart only) is compared for
# equality with the one the previous run saw (state\shutdown-seen.txt; this phone's clock is not used as a clock). A crash, hang
# or forced reset leaves it unchanged -> counted as before (2 in a row, then no early re-arm). First run or unreadable -> counted.
# (d) same boot 431, second effect: the restart also fell between "IPA: enabling" (pnputil clears ConfigFlags bit 0 of the IPA node)
# and the write that puts the bit back 12 s later, so every later boot found the IPA started by PnP and stopped for ever at
# "IPA not held disabled at boot (problem 0)"; no path repaired it. Now: the bit is put back right after the enable returns
# (and re-checked at each mark of the 12 s watch), every write of it is flushed to disk (RegFlushKey), and the boot guard
# repairs a cleared bit for the next boot and keeps the marker instead of stopping for ever (state\ipafix.txt: at most 2
# repairs in a row, then the old stop). Nothing is started for the modem in a boot whose IPA was not held disabled.
# 2026-11-28 port1 (docs/clean-install.md 9.3): nothing tied to THIS installation is left in the identification steps; on
# today's phone every value resolves to what the constants were (one "port:" log line shows them).
#   - ESP = the one EFI system partition of the system disk (GPT type); no partition number, offset or size;
#   - the system drive comes from $env:SystemDrive (the disk lookup and <system drive>\Q2qModem);
#   - the q2qrfsfile store folder is the folder of the running driver (Services\Q2QRFSFILE ImagePath), which must be a
#     q2qrfsfile.inf_* package folder of the DriverStore; no fixed folder name;
#   - qcGLINK: the file its ImagePath points to must have the pinned hash; no fixed file name or path;
#   - the stock QCREMOTEFS service may not exist at all (clean install); if it exists it must be Stopped and Start 4.
# Content pins stay (driver, firmware and tool hashes): they bind content, not an installation.
# Same version, one robustness fix of the kind found in P2-C (a restart cutting a step half-way): the size check of the four EFS
# copies no longer stops the run. The copies are rewritten from the golden set a few lines later (step 2b, hash-verified), and a
# boot that ends in the middle of that copy (up ~42-50 s) leaves a short file; the old check then stopped every later boot.
param([string]$Root = "$env:windir\Q2qDataUp", [switch]$FromInstallHook)   # -FromInstallHook: the first run, inside the one-shot dataup-install hook
$ErrorActionPreference = 'Continue'
$logDir = Join-Path $Root 'log'
$log = Join-Path $logDir 'dataup.log'
function Up { [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) }
function Note($t) {
    try {
        if (-not (Test-Path -LiteralPath $logDir)) { New-Item -ItemType Directory -Force $logDir | Out-Null }
        if ((Test-Path -LiteralPath $log) -and (Get-Item -LiteralPath $log).Length -gt 262144) {
            $l1 = Join-Path $logDir 'dataup.1.log'; $l2 = Join-Path $logDir 'dataup.2.log'
            if (Test-Path -LiteralPath $l2) { Remove-Item -LiteralPath $l2 -Force }
            if (Test-Path -LiteralPath $l1) { Rename-Item -LiteralPath $l1 -NewName 'dataup.2.log' }
            Rename-Item -LiteralPath $log -NewName 'dataup.1.log'
        }
        $line = (Get-Date -Format o) + ' up ' + (Up) + ' ' + (("$t" -replace '\d{9,}', '<n>')) + "`r`n"
        $fs = [System.IO.File]::Open($log, 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close()
    } catch { }
}
$script:ipaEnabled = $false; $script:ipaId = $null
function IpaDisableKeep([switch]$Quiet) {
    # put the node back to the boot state the next run expects (CONFIGFLAG_DISABLED); the running device is not touched
    if (-not $script:ipaId) { return }
    try {
        $k = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey("SYSTEM\CurrentControlSet\Enum\$($script:ipaId)", $true)
        $cf = [int]$k.GetValue('ConfigFlags', 0); if (($cf -band 1) -eq 0) { $k.SetValue('ConfigFlags', ($cf -bor 1), [Microsoft.Win32.RegistryValueKind]::DWord); $k.Flush() }
        if (-not $Quiet -or ($cf -band 1) -eq 0) { Note ('ipa node ConfigFlags ' + $cf + ' -> ' + $k.GetValue('ConfigFlags') + ' (flushed)') }; $k.Close()
    } catch { Note ('ipa ConfigFlags restore failed: ' + $_.Exception.GetType().Name) }
}
$script:earlyArmed = $false
function MarkerPath { if ($script:espRoot) { Join-Path $script:espRoot 'q2q\ipa-pil.once' } else { $null } }
function MarkerArm {
    $mk = MarkerPath; if (-not $mk) { return $false }
    try {
        if (-not (Test-Path -LiteralPath $mk)) { $fs = [System.IO.File]::Open($mk, 'CreateNew', 'Write', 'None'); $b = [System.Text.Encoding]::ASCII.GetBytes("q2q-ipa-pil`n"); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close() }
        try { [void][Q2qCm]::FlushVolume($script:espRoot) } catch { }
    } catch { Note ('marker arm failed: ' + $_.Exception.GetType().Name) }
    return (Test-Path -LiteralPath $mk)
}
function MarkerDisarm {
    $mk = MarkerPath; if (-not $mk) { return }
    try { if (Test-Path -LiteralPath $mk) { Remove-Item -LiteralPath $mk -Force -ErrorAction Stop }; try { [void][Q2qCm]::FlushVolume($script:espRoot) } catch { } } catch { Note ('marker disarm failed: ' + $_.Exception.GetType().Name) }
    Note ('early marker removed again: present=' + (Test-Path -LiteralPath $mk))
}
function Stop-Up($t) {
    Note "STOP $t"
    if ($script:earlyArmed) { MarkerDisarm; Remove-Item -LiteralPath (Join-Path $Root 'state\open.txt') -Force -ErrorAction SilentlyContinue }
    if ($script:ipaEnabled) { IpaDisableKeep }
    try { Set-Content -LiteralPath (Join-Path $Root 'state\last-result.txt') -Value ("$(Get-Date -Format o) stop: $t") } catch { }
    exit 0
}
# ---- 0. preconditions (no writes for the modem before all of them pass) ----
New-Item -ItemType Directory -Force (Join-Path $Root 'state') | Out-Null
if (Test-Path -LiteralPath (Join-Path $Root 'disabled')) { Note 'kill switch present: nothing done'; exit 0 }
# ---- fast1 (2026-11-29): compiled helper types cached as DLLs in <Root>\cache (name + SHA-256 of the source text); a
# compile on every boot cost several seconds before the modem start. Any cache problem falls back to the in-memory compile. ----
function Q2qAddType($name, $text) {
    try {
        $h = [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash([Text.Encoding]::UTF8.GetBytes($text))).Replace('-', '').Substring(0, 16)
        $dir = Join-Path $Root 'cache'; $dll = Join-Path $dir "$name-$h.dll"
        if (-not (Test-Path -LiteralPath $dll)) {
            New-Item -ItemType Directory -Force $dir | Out-Null
            $tmp = Join-Path $dir "$name-$h-new.dll"; Remove-Item -LiteralPath $tmp -ErrorAction SilentlyContinue
            Add-Type -TypeDefinition $text -OutputAssembly $tmp -OutputType Library -ErrorAction Stop
            Move-Item -LiteralPath $tmp -Destination $dll -Force
        }
        Add-Type -Path $dll -ErrorAction Stop; return
    } catch { Note ("type cache ${name}: " + $_.Exception.Message + ' (compiled in memory instead)') }
    Add-Type -TypeDefinition $text
}
# ---- fast5 (2026-12-09, cel): also the ESP lookup (Get-Partition) and the ESP cache flush (Get-Volume | Write-VolumeCache) leave
# CIM: volumes of the system disk by IOCTL_STORAGE_GET_DEVICE_NUMBER, the EFI system partition by IOCTL_DISK_GET_PARTITION_INFO_EX
# (GPT type c12a7328-...), the same single-ESP rule (Q2qEspPick) and the same \\?\Volume{...}\ access path; flush = FlushFileBuffers
# on the volume handle. ----
# ---- fast4 (2026-12-09, cel: boot latency): no CIM/WMI on the modem path. du2/du3 showed >25 s of this script spent in CIM
# calls (Win32_OperatingSystem, Win32_SystemDriver, Get-PnpDevice/Get-PnpDeviceProperty) while WMI is saturated at boot. The same
# facts come from the kernel (boot time: NtQuerySystemInformation SystemTimeOfDayInformation, the source of LastBootUpTime), the
# configuration manager (present devnode, started, problem: CM_Locate_DevNodeW/CM_Get_DevNode_Status, as Get-PnpDevice's Status /
# DEVPKEY_Device_ProblemCode) and the device registry keys (HardwareID, Service, Driver -> DriverVersion). Same checks, same
# decisions; only how they are read changes. ----
Q2qAddType 'cm' @'
using System;
using System.Collections.Generic;
using System.Runtime.InteropServices;
using Microsoft.Win32;
using System.Text;
public static class Q2qCm {
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr CreateFileW(string n, uint acc, uint share, IntPtr sa, uint disp, uint flags, IntPtr t);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool DeviceIoControl(IntPtr h, uint code, IntPtr inb, uint insz, byte[] outb, uint outsz, out uint ret, IntPtr ov);
    [DllImport("kernel32.dll", SetLastError = true)] static extern bool FlushFileBuffers(IntPtr h);
    [DllImport("kernel32.dll")] static extern bool CloseHandle(IntPtr h);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern IntPtr FindFirstVolumeW(StringBuilder name, uint len);
    [DllImport("kernel32.dll", CharSet = CharSet.Unicode, SetLastError = true)] static extern bool FindNextVolumeW(IntPtr h, StringBuilder name, uint len);
    [DllImport("kernel32.dll")] static extern bool FindVolumeClose(IntPtr h);
    static readonly IntPtr BAD = new IntPtr(-1);
    static IntPtr Open(string dev, uint access) { return CreateFileW(dev, access, 3, IntPtr.Zero, 3, 0, IntPtr.Zero); }
    // IOCTL_STORAGE_GET_DEVICE_NUMBER: disk number of a volume / drive; -1 on error
    static long DiskOf(string dev, out uint part) {
        part = 0; IntPtr h = Open(dev, 0); if (h == BAD) return -1;
        try { byte[] b = new byte[12]; uint r; if (!DeviceIoControl(h, 0x2D1080, IntPtr.Zero, 0, b, 12, out r, IntPtr.Zero)) return -1;
              part = BitConverter.ToUInt32(b, 8); return BitConverter.ToUInt32(b, 4); }
        finally { CloseHandle(h); }
    }
    // IOCTL_DISK_GET_PARTITION_INFO_EX: GPT partition type of a volume (Guid.Empty if not GPT or on error)
    static Guid GptType(string dev, out uint partNo) {
        partNo = 0; IntPtr h = Open(dev, 0); if (h == BAD) return Guid.Empty;
        try { byte[] b = new byte[144]; uint r; if (!DeviceIoControl(h, 0x70048, IntPtr.Zero, 0, b, 144, out r, IntPtr.Zero)) return Guid.Empty;
              if (BitConverter.ToInt32(b, 0) != 1) return Guid.Empty;
              partNo = BitConverter.ToUInt32(b, 24); byte[] g = new byte[16]; Array.Copy(b, 32, g, 0, 16); return new Guid(g); }
        finally { CloseHandle(h); }
    }
    // the EFI system partitions on the disk of the system drive: "\\?\Volume{...}\|<partition number>" each (Get-Partition's AccessPaths/PartitionNumber)
    public static string[] Esp(char sysDrive) {
        List<string> l = new List<string>(); uint p;
        long sysDisk = DiskOf(@"\\.\" + sysDrive + ":", out p); if (sysDisk < 0) return l.ToArray();
        Guid espType = new Guid("c12a7328-f81f-11d2-ba4b-00a0c93ec93b");
        StringBuilder sb = new StringBuilder(260); IntPtr f = FindFirstVolumeW(sb, 260); if (f == BAD) return l.ToArray();
        try {
            do {
                string vol = sb.ToString(); string dev = vol.TrimEnd('\\'); uint q, partNo;
                if (DiskOf(dev, out q) == sysDisk && GptType(dev, out partNo) == espType) l.Add(vol + "|" + partNo);
            } while (FindNextVolumeW(f, sb, 260));
        } finally { FindVolumeClose(f); }
        return l.ToArray();
    }
    // Write-VolumeCache: flush the volume (needs write access to the volume handle; SYSTEM has it)
    public static bool FlushVolume(string vol) {
        IntPtr h = Open(vol.TrimEnd('\\'), 0xC0000000); if (h == BAD) return false;
        try { return FlushFileBuffers(h); } finally { CloseHandle(h); }
    }
    [DllImport("cfgmgr32.dll", CharSet = CharSet.Unicode)] static extern int CM_Locate_DevNodeW(out uint dn, string id, uint flags);
    [DllImport("cfgmgr32.dll")] static extern int CM_Get_DevNode_Status(out uint status, out uint problem, uint dn, uint flags);
    [DllImport("ntdll.dll")] static extern int NtQuerySystemInformation(int cls, byte[] buf, int len, out int ret);
    const uint DN_HAS_PROBLEM = 0x400;
    // instance ids of enumerator\devPrefix* (case-insensitive prefix on the device key, as Get-PnpDevice -InstanceId 'ENUM\PREFIX*')
    public static string[] Ids(string enumerator, string devPrefix, bool presentOnly) {
        List<string> l = new List<string>();
        using (RegistryKey e = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Enum\" + enumerator)) {
            if (e == null) return l.ToArray();
            foreach (string d in e.GetSubKeyNames()) {
                if (!d.StartsWith(devPrefix, StringComparison.OrdinalIgnoreCase)) continue;
                using (RegistryKey k = e.OpenSubKey(d)) {
                    if (k == null) continue;
                    foreach (string i in k.GetSubKeyNames()) {
                        string id = enumerator + "\\" + d + "\\" + i; uint dn;
                        if (!presentOnly || CM_Locate_DevNodeW(out dn, id, 0) == 0) l.Add(id);
                    }
                }
            }
        }
        return l.ToArray();
    }
    // DEVPKEY_Device_ProblemCode: the problem of a present devnode, 0 without DN_HAS_PROBLEM; null when not present
    public static object Problem(string id) {
        uint dn, st, pr;
        if (CM_Locate_DevNodeW(out dn, id, 0) != 0 || CM_Get_DevNode_Status(out st, out pr, dn, 0) != 0) return null;
        return (st & DN_HAS_PROBLEM) != 0 ? (int)pr : 0;
    }
    // Get-PnpDevice .Status: OK = present without a problem, Error = has a problem, Unknown = not present
    public static string Status(string id) {
        uint dn, st, pr;
        if (CM_Locate_DevNodeW(out dn, id, 0) != 0 || CM_Get_DevNode_Status(out st, out pr, dn, 0) != 0) return "Unknown";
        return (st & DN_HAS_PROBLEM) != 0 ? "Error" : "OK";   // Win32_PnPEntity.Status: present without a problem = OK
    }
    public static object Reg(string id, string value) {
        using (RegistryKey k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Enum\" + id)) { return k == null ? null : k.GetValue(value); }
    }
    public static string DriverVersion(string id) {
        string drv = Reg(id, "Driver") as string; if (drv == null) return null;
        using (RegistryKey k = Registry.LocalMachine.OpenSubKey(@"SYSTEM\CurrentControlSet\Control\Class\" + drv)) { return k == null ? null : k.GetValue("DriverVersion") as string; }
    }
    public static DateTime BootTimeUtc() {
        byte[] b = new byte[48]; int r;
        if (NtQuerySystemInformation(3, b, b.Length, out r) != 0) return DateTime.MinValue;
        return DateTime.FromFileTimeUtc(BitConverter.ToInt64(b, 0));
    }
}
'@
function Q2qDev($enumerator, $prefix, [switch]$PresentOnly) {
    @([Q2qCm]::Ids($enumerator, $prefix, [bool]$PresentOnly) | ForEach-Object { [pscustomobject]@{ InstanceId = $_; Status = [Q2qCm]::Status($_) } })
}
function Q2qDrvState($name) {
    Add-Type -AssemblyName System.ServiceProcess -ErrorAction SilentlyContinue
    $d = @([System.ServiceProcess.ServiceController]::GetDevices() | Where-Object { $_.ServiceName -eq $name })
    if ($d.Count -eq 1) { "$($d[0].Status)" } else { $null }
}
$bootTime = $null; try { $bt = [Q2qCm]::BootTimeUtc(); if ($bt -gt [DateTime]::MinValue) { $bootTime = $bt.ToLocalTime() } } catch { }   # fast4
$bootKey = if ($bootTime) { $bootTime.ToUniversalTime().ToString('yyyyMMddTHHmmss') } else { 'unknown' }
$stateFile = Join-Path $Root 'state\last-boot.txt'
$prev = (Get-Content -LiteralPath $stateFile -ErrorAction SilentlyContinue | Select-Object -First 1)
if ($bootKey -eq 'unknown' -or $prev -eq $bootKey) { Note "already ran in this boot or boot time unknown ($bootKey): nothing done"; exit 0 }
Set-Content -LiteralPath $stateFile -Value $bootKey
Note "start q2qdataup boot=$bootKey"
# ---- 0a. switcharm (c): did the session of the previous run end with a clean shutdown/restart? (fail-safe: anything unclear = no) ----
$script:prevClean = $false
try {
    $stB = (Get-ItemProperty -LiteralPath 'HKLM:\SYSTEM\CurrentControlSet\Control\Windows' -Name ShutdownTime -ErrorAction Stop).ShutdownTime
    $stNow = if ($stB -is [byte[]] -and $stB.Length -eq 8) { [BitConverter]::ToString($stB) } else { '' }
    $stF = Join-Path $Root 'state\shutdown-seen.txt'
    $stPrev = "$(Get-Content -LiteralPath $stF -Raw -ErrorAction SilentlyContinue)".Trim()
    if ($stNow -and $stPrev -match '^[0-9A-F]{2}(-[0-9A-F]{2}){7}$' -and $stNow -ne $stPrev) { $script:prevClean = $true }
    if ($stNow) { Set-Content -LiteralPath $stF -Value $stNow }
    Note ('previous session clean shutdown=' + $script:prevClean + ' (ShutdownTime ' + $(if (-not $stNow) { 'unreadable' } elseif (-not $stPrev) { 'first seen' } elseif ($stNow -eq $stPrev) { 'unchanged' } else { 'changed' }) + ')')
} catch { Note ('ShutdownTime not read (previous session counted as not clean): ' + $_.Exception.GetType().Name) }
# ---- 0b. 2026-11-26 (persist boots 1-9): the boot service runs as a Task Scheduler task, whose default priority 7 gives the process
# (and the q2qload / pnputil children it starts) a below-normal CPU class and lowered I/O and memory priorities. Every good modem
# start so far came from the LocalSystem trial hook (normal priorities: all trials and persist boot 1); from the task 1 of 8 boots
# was good, the rest failed at AMSS +4 s with fs_rmts_pm.c:1254. The process is put back to normal priorities here, before any
# child is started (children inherit I/O and memory priority; a normal parent gives a normal class). Before/after values logged.
Q2qAddType 'prio' @"
using System;
using System.Runtime.InteropServices;
public static class Q2qPrio {
    [DllImport("kernel32.dll")] static extern IntPtr GetCurrentProcess();
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool GetProcessInformation(IntPtr h, int cls, ref uint v, uint size);
    [DllImport("kernel32.dll", SetLastError=true)] static extern bool SetProcessInformation(IntPtr h, int cls, ref uint v, uint size);
    [DllImport("ntdll.dll")] static extern int NtQueryInformationProcess(IntPtr h, int cls, ref uint v, uint size, IntPtr ret);
    [DllImport("ntdll.dll")] static extern int NtSetInformationProcess(IntPtr h, int cls, ref uint v, uint size);
    public static string State() {
        uint m = 0, io = 0; IntPtr h = GetCurrentProcess();
        bool okm = GetProcessInformation(h, 0, ref m, 4); int st = NtQueryInformationProcess(h, 33, ref io, 4, IntPtr.Zero);
        return "memprio=" + (okm ? m.ToString() : "?") + " ioprio=" + (st == 0 ? io.ToString() : ("st0x" + st.ToString("x")));
    }
    public static string Normal() {
        uint m = 5, io = 2; IntPtr h = GetCurrentProcess();
        bool okm = SetProcessInformation(h, 0, ref m, 4); int st = NtSetInformationProcess(h, 33, ref io, 4);
        return "set memprio=5 ok=" + okm + " ioprio=2 st=0x" + st.ToString("x");
    }
}
"@
try {
    $me = [System.Diagnostics.Process]::GetCurrentProcess()
    $before = 'class=' + $me.PriorityClass + ' ' + [Q2qPrio]::State()
    $me.PriorityClass = [System.Diagnostics.ProcessPriorityClass]::Normal
    $r = [Q2qPrio]::Normal()
    $me.Refresh()
    Note ('process priority before: ' + $before + ' | ' + $r + ' | after: class=' + $me.PriorityClass + ' ' + [Q2qPrio]::State())
} catch { Note ('process priority change failed: ' + $_.Exception.GetType().Name) }
$cfg = @{}
foreach ($l in (Get-Content -LiteralPath (Join-Path $Root 'dataup.cfg') -ErrorAction SilentlyContinue)) { if ($l -match '^\s*([A-Za-z]+)\s*=\s*(\S+)\s*$') { $cfg[$matches[1]] = $matches[2] } }
$wantQcipa = "$($cfg['QcipaStore'])"; if ($wantQcipa -notmatch '^[0-9A-F]{8}$') { Stop-Up 'dataup.cfg QcipaStore missing' }
# ---- port1: resolution helpers (pure functions; test/test_port.ps1 runs exactly this block on the host) ----
function Q2qImageFile([string]$imagePath) {
    # a driver ImagePath as the registry holds it -> the file on the running system; $null when the form is not known
    if (-not $imagePath) { return $null }
    $p = $imagePath.Trim().Trim('"')
    if ($p -match '^\\SystemRoot\\(.+)$') { return (Join-Path $env:windir $Matches[1]) }
    if ($p -match '^%SystemRoot%\\(.+)$') { return (Join-Path $env:windir $Matches[1]) }
    if ($p -match '^\\\?\?\\([A-Za-z]:\\.+)$') { return $Matches[1] }
    if ($p -match '^[A-Za-z]:\\.+$') { return $p }
    if ($p -match '^System32\\.+$') { return (Join-Path $env:windir $p) }
    return $null
}
function Q2qEspPick($parts) {
    # THE ESP of the system disk: exactly one partition with the EFI system GPT type
    $esp = @($parts | Where-Object { $_.GptType -eq '{c12a7328-f81f-11d2-ba4b-00a0c93ec93b}' })
    if ($esp.Count -ne 1) { return $null }
    return $esp[0]
}
function Q2qRfsStore([string]$rfsFile) {
    # the folder the running q2qrfsfile driver was loaded from; it must be a q2qrfsfile.inf_* package folder of the DriverStore
    if (-not $rfsFile) { return $null }
    $d = Split-Path -Parent $rfsFile; $repo = Join-Path $env:windir 'System32\DriverStore\FileRepository'
    if ((Split-Path -Parent $d) -ne $repo -or (Split-Path -Leaf $d) -notlike 'q2qrfsfile.inf_*') { return $null }
    return $d
}
function Q2qStockRfsIdle($svcStatus, $start, [int]$devCount) {
    # the stock remote-fs driver cannot run: no device of it, and its service is absent (clean install) or Stopped with Start 4
    if ($devCount -ne 0) { return $false }
    if ($null -eq $svcStatus -and $null -eq $start) { return $true }
    return ("$svcStatus" -eq 'Stopped' -and $start -eq 4)
}
# ---- end of the port1 resolution helpers ----
$sysDrive = "$env:SystemDrive"   # port1: no fixed drive letter (C: on today's phone)
function EspFind {
    # fast5: no CIM (see the fast5 note); the same rule as Q2qEspPick: exactly one EFI system partition on the system disk
    try { $r = @([Q2qCm]::Esp($sysDrive[0])) } catch { $r = @() }
    if ($r.Count -ne 1) { return $null }
    $script:espPart = [int]($r[0].Split('|')[1])
    return $r[0].Split('|')[0]
}
$espRoot = EspFind
$script:espRoot = $espRoot
if (-not $espRoot) { Stop-Up 'ESP not identified' }
$switchReq = Test-Path -LiteralPath (Join-Path $espRoot 'q2q\switch-to-android.once')   # switcharm (b): handled below, once the UEFI record can be read
$armedTxt = "$env:windir\Q2qTrialHook\armed.txt"
if (-not $switchReq -and (Test-Path -LiteralPath $armedTxt) -and -not ($FromInstallHook -and (Get-Content -LiteralPath $armedTxt -Raw).Trim() -eq 'dataup-install')) {
    $an = (Get-Content -LiteralPath $armedTxt -Raw).Trim(); $sj = "$env:windir\Q2qTrialHook\$an\started.jsonl"
    # 2026-11-26: an observe-only test hook (dataup-observe*: TWRP staging, q2qwdog, WWAN observer; it never touches the modem,
    # the IPA or their registry) does not own the modem path, so it does not stop the bring-up
    if ($an -like 'dataup-observe*') { Note "observe-only hook $an armed in this boot: not a modem writer, bring-up continues" }
    elseif (-not (Test-Path -LiteralPath $sj) -or ((Get-Item -LiteralPath $sj).LastWriteTime -gt $bootTime)) { Stop-Up "trial hook $an armed or running in this boot" }
}
Q2qAddType 'du' @'
using System;
using System.Runtime.InteropServices;
public static class Q2qDu {
    [DllImport("advapi32.dll", CharSet = CharSet.Unicode)]
    static extern int RegGetValueW(IntPtr key, string sub, string value, uint flags, out uint type, byte[] data, ref uint size);
    public static byte[] Reg(string sub, string value) {
        IntPtr hklm = new IntPtr(unchecked((int)0x80000002)); uint type, size = 0;
        if (RegGetValueW(hklm, sub, value, 0xFFFF, out type, null, ref size) != 0 || size == 0) return null;
        byte[] data = new byte[size];
        if (RegGetValueW(hklm, sub, value, 0xFFFF, out type, data, ref size) != 0) return null;
        Array.Resize(ref data, (int)size); return data;
    }
    [DllImport("kernel32.dll", SetLastError=true, CharSet=CharSet.Unicode)]
    static extern uint GetFirmwareEnvironmentVariableW(string name, string guid, byte[] buf, uint size);
    [DllImport("advapi32.dll", SetLastError=true)] static extern bool OpenProcessToken(IntPtr h, uint a, out IntPtr t);
    [DllImport("advapi32.dll", SetLastError=true, CharSet=CharSet.Unicode)] static extern bool LookupPrivilegeValue(string s, string n, out long l);
    [DllImport("advapi32.dll", SetLastError=true)] static extern bool AdjustTokenPrivileges(IntPtr t, bool d, ref TP n, uint l, IntPtr p, IntPtr r);
    [DllImport("kernel32.dll")] static extern IntPtr GetCurrentProcess();
    [StructLayout(LayoutKind.Sequential, Pack=4)] struct TP { public uint Count; public long Luid; public uint Attr; }
    public static byte[] Fw(string name, string guid) {
        IntPtr t; OpenProcessToken(GetCurrentProcess(), 0x28, out t);
        TP tp = new TP(); tp.Count = 1; tp.Attr = 2; LookupPrivilegeValue(null, "SeSystemEnvironmentPrivilege", out tp.Luid);
        AdjustTokenPrivileges(t, false, ref tp, 0, IntPtr.Zero, IntPtr.Zero);
        byte[] b = new byte[512]; uint n = GetFirmwareEnvironmentVariableW(name, guid, b, 512);
        tp.Attr = 0; AdjustTokenPrivileges(t, false, ref tp, 0, IntPtr.Zero, IntPtr.Zero);
        if (n == 0) return null; Array.Resize(ref b, (int)n); return b;
    }
}
'@
# ---- 0c. switcharm (b): the agent's switch-to-Android boot. Nothing is started for the modem (as before); when this boot's
# UEFI loaded and authenticated PAS 15 (so the marker was armed and is now consumed) it is armed again for the next Windows
# boot. earlyArmed stays false: the Stop-Up below keeps it, and the run is not counted in open.txt. ----
if ($switchReq) {
    $sv = [Q2qDu]::Fw('Q2qIpaVote', '{2e819bca-9385-44b1-adca-9807a29c1d89}')
    if ($null -ne $sv -and $sv.Length -ge 420 -and [BitConverter]::ToUInt32($sv, 0) -eq 7 -and [BitConverter]::ToUInt32($sv, 4) -eq 0 -and [BitConverter]::ToUInt32($sv, 284) -eq 9 -and [BitConverter]::ToUInt32($sv, 340) -eq 0) {
        Note ('switch-to-Android boot: PAS 15 was loaded in UEFI (stage 9), next-boot marker armed=' + (MarkerArm))
    } else { Note 'switch-to-Android boot: PAS 15 not loaded in UEFI this boot, marker not touched' }
    Stop-Up 'switch-to-Android request present: the dual-boot agent owns this boot'
}
# ---- 1. UEFI record: IP0 vote done and PAS 15 loaded and authenticated in this boot (the one-shot marker was armed) ----
$vote = [Q2qDu]::Fw('Q2qIpaVote', '{2e819bca-9385-44b1-adca-9807a29c1d89}')
if ($null -eq $vote -or $vote.Length -lt 420) { Note ('UEFI record absent or short (' + $(if ($vote) { $vote.Length } else { 'null' }) + '): this boot has no IPA firmware (marker not armed or not the data UEFI); nothing done'); exit 0 }
$u = @(0..([int]($vote.Length / 4) - 1) | ForEach-Object { [BitConverter]::ToUInt32($vote, 4 * $_) })
Note ('uefi record v' + $u[0] + ' vote=' + $u[1] + ' scm stage=' + $u[71] + ' auth st=0x{0:x}' -f $u[85])
if ($u[0] -ne 7 -or $u[1] -ne 0) { Stop-Up 'UEFI IP0 vote not done' }
if ($u[71] -ne 9 -or $u[85] -ne 0) {
    Note 'PAS 15 not loaded in UEFI this boot (marker absent): nothing done'
    # rearm1 (b): recovery re-arm for the next boot
    $lrt = "$(Get-Content -LiteralPath (Join-Path $Root 'state\last-result.txt') -Raw -ErrorAction SilentlyContinue)".Trim()
    $rec = Join-Path $Root 'state\recover.txt'
    if (($lrt -match ' ok$' -or $lrt -match 'stop: switch-to-Android request present' -or $lrt -match 'stop: IPA node was enabled at boot') -and -not (Test-Path -LiteralPath $rec)) {
        Set-Content -LiteralPath $rec -Value $bootKey
        Note ('recovery: last finished run [' + ($lrt -replace '^\S+ ', '') + '], marker re-armed for the next boot=' + (MarkerArm))
    } else { Note ('recovery: not re-armed (last finished run [' + ($lrt -replace '^\S+ ', '') + '], recover pending=' + (Test-Path -LiteralPath $rec) + ')') }
    exit 0
}
# ---- 1b. switcharm (a): early re-arm of the next-boot marker, here instead of after "IPA OK" (removed again by any Stop-Up
# below). This boot's UEFI load is proven good (stage 9, auth 0) and Windows is up, so a normal restart, shutdown or switch from
# now on leaves the next boot with data. open.txt bounds a crash loop exactly as before; (c) a run that was left by a clean
# shutdown is not an unfinished-by-crash run and is not counted. ----
$openF = Join-Path $Root 'state\open.txt'
$openN = 1; $po = "$(Get-Content -LiteralPath $openF -Raw -ErrorAction SilentlyContinue)".Trim(); if ($po -match '^[0-9]+$') { $openN = [int]$po + 1 }
if ($openN -gt 1 -and $script:prevClean) { Note "previous session ended with a clean shutdown: $($openN - 1) unfinished early run(s) not counted"; $openN = 1 }
if ($openN -le 2) {
    Set-Content -LiteralPath $openF -Value $openN
    $script:earlyArmed = $true
    Note ("next-boot marker armed early=" + (MarkerArm) + " (unfinished early runs in a row: $openN)")
} else { Note "early re-arm skipped: $($openN - 1) earlier runs re-armed early and never finished (marker only after AMSS OK)" }
# ---- 2. platform guards (as the trial hook) ----
$hklm = [Microsoft.Win32.Registry]::LocalMachine
$tb = $hklm.OpenSubKey('SYSTEM\CurrentControlSet\Services\qcGLINK\Parameters\SMP2P_interrupts')
$e3 = if ($tb) { $tb.OpenSubKey('3') } else { $null }
if (-not $tb -or $tb.GetValue('NumSmp2pInterrupts') -ne 4 -or -not $e3 -or ('{0}/{1}/{2}' -f $e3.GetValue('Host'), $e3.GetValue('Processor'), $e3.GetValue('irq')) -ne '1/2/2') { Stop-Up 'SMP2P table lacks the modem entry' }
$gFile = Q2qImageFile ((Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcGLINK' -ErrorAction SilentlyContinue).ImagePath)   # port1
$gw = [Diagnostics.Stopwatch]::StartNew()
do { $gDrv = [pscustomobject]@{ State = (Q2qDrvState 'qcGLINK') }; if ($gDrv.State) { break }; Start-Sleep -Seconds 2 } while ($gw.Elapsed.TotalSeconds -lt 40)
$gDev = @(Q2qDev 'ACPI' 'QCOM1A84' -PresentOnly)   # fast4
$gHash = if ($gFile -and (Test-Path -LiteralPath $gFile)) { (Get-FileHash -LiteralPath $gFile -Algorithm SHA256).Hash } else { 'missing' }
if ($gHash -ne '5D5F242BE955EB6220F629ECFF9E0092D433D3A28349592E3C83EEEE3CC02E3F' -or $gDrv.State -ne 'Running' -or $gDev.Count -ne 1 -or $gDev[0].Status -ne 'OK') { Stop-Up 'patched qcglink not running' }
$amss = @(Q2qDev 'ACPI' 'QCOM1A1C' -PresentOnly)   # fast4
if ($amss.Count -ne 1) { Stop-Up "AMSS instances=$($amss.Count)" }
$id = $amss[0].InstanceId
$hw = @([Q2qCm]::Reg($id, 'HardwareID')) -join ','   # fast4
$code = [Q2qCm]::Problem($id)   # fast4
Note "AMSS problem=$code"
if ($hw -match 'SUBSYS_' -or $code -ne 31) { Stop-Up "AMSS not idle at boot (problem $code)" }
$instKey = "SYSTEM\CurrentControlSet\Enum\$id"
$driverPath = "SYSTEM\CurrentControlSet\Control\Class\" + $hklm.OpenSubKey($instKey).GetValue('Driver')
$devPath = "$instKey\Device Parameters"
if ($hklm.OpenSubKey("$driverPath\AMSS") -or $hklm.OpenSubKey("$devPath\Resources") -or $hklm.OpenSubKey("$devPath\Mappings")) { Stop-Up 'AMSS configuration keys exist already' }
$rfsImg = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\Q2QRFSFILE' -ErrorAction SilentlyContinue).ImagePath
$rfsFile = Q2qImageFile $rfsImg
$store = Q2qRfsStore $rfsFile   # port1: the folder of the running driver, not a fixed package folder name
$rfsHash = if ($rfsFile -and (Test-Path -LiteralPath $rfsFile)) { (Get-FileHash -LiteralPath $rfsFile -Algorithm SHA256).Hash } else { 'missing' }
if ((Get-Service Q2QRFSFILE -ErrorAction SilentlyContinue).Status -ne 'Running' -or $rfsHash -ne '273162B1C3F7DD4E04E8BA61EB9D9B763579C2C7C1AF69A338C457F326A83823' -or -not $store) { Stop-Up 'buffered RFS 273162B1 not running from its store folder' }
$stockStart = (Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\QCREMOTEFS' -ErrorAction SilentlyContinue).Start
# 2026-12-09 fast3 (cel, boot latency): the two unfiltered Get-PnpDevice enumerations (all devices through CIM, ~5-7 s each
# while WMI is busy at boot) become InstanceId-filtered queries, as fast1 did for the others; same devices, same counts.
$stockDev = @(Q2qDev 'ACPI' 'QCOM1A15').Count + @(Q2qDev 'ACPI' 'VEN_QCOM&DEV_1A15').Count   # fast4
if (-not (Q2qStockRfsIdle (Get-Service QCREMOTEFS -ErrorAction SilentlyContinue).Status $stockStart $stockDev)) { Stop-Up 'stock RFS could run' }
foreach ($n in @{ 'bootmodem_fs1' = 3145728; 'bootmodem_fs2' = 3145728; 'bootmodem_fsg' = 3145728; 'bootmodem_fsc' = 131072 }.GetEnumerator()) {
    $i = Get-Item -LiteralPath (Join-Path $store $n.Key) -ErrorAction SilentlyContinue
    if (-not $i -or $i.Length -ne $n.Value) { Note "EFS copy $($n.Key) missing or wrong size (left by a boot that ended during the golden restore): rewritten from the golden set in step 2b" }
}
$fw = "$sysDrive\Q2qModem\fw"; $mbn = "$fw\qcmpss8350.mbn"; $rams = "$fw\RAMS.bin"
if ((Get-FileHash -LiteralPath $mbn -Algorithm SHA256).Hash -ne '79F8285F8C762DE944AC7ED8C52082DE297E18BA779A79CE8146761FB90BD6C2') { Stop-Up 'modem image hash' }
if ((Get-FileHash -LiteralPath $rams -Algorithm SHA256).Hash -ne '71290BDA6EB1A7CC792E79949D6DFCAA371BEBA1DCBDD241B3FC70E023FA993A') { Stop-Up 'RAMS hash' }
$files = @(Get-ChildItem -LiteralPath "$fw\image" -Recurse -File -ErrorAction SilentlyContinue)
if ($files.Count -ne 46) { Stop-Up "firmware files=$($files.Count)" }
$pilEnum = $hklm.OpenSubKey('SYSTEM\CurrentControlSet\Enum\ACPI\QCOM1AE0')
$pil = if ($pilEnum) { $hklm.OpenSubKey("SYSTEM\CurrentControlSet\Enum\ACPI\QCOM1AE0\$(@($pilEnum.GetSubKeyNames())[0])\Device Parameters\SubsystemLoad\MODEM") } else { $null }
function U32($v) { return [BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$v), 0) }
if (-not $pil -or (U32 $pil.GetValue('MemoryAddress')) -ne [uint32]2340421632 -or (U32 $pil.GetValue('MemoryReservation')) -ne [uint32]268435456) { Stop-Up 'PIL MODEM values differ' }
function Overlap([uint64]$a, [uint64]$z) {
    $b = [Q2qDu]::Reg('HARDWARE\RESOURCEMAP\System Resources\Physical Memory', '.Translated')
    if ($null -eq $b) { return [decimal]-1 }
    $sum = [decimal]0; $p = 4
    for ($f = 0; $f -lt [BitConverter]::ToUInt32($b, 0); $f++) {
        $n = [BitConverter]::ToUInt32($b, $p + 12); $p += 16
        for ($i = 0; $i -lt $n; $i++) {
            $type = $b[$p]; $flags = [BitConverter]::ToUInt16($b, $p + 2)
            if ($type -eq 3 -or $type -eq 7) {
                [uint64]$len = [BitConverter]::ToUInt32($b, $p + 12)
                if ($flags -band 0x200) { $len = $len -shl 8 } elseif ($flags -band 0x400) { $len = $len -shl 16 } elseif ($flags -band 0x800) { $len = $len -shl 32 }
                [uint64]$s = [BitConverter]::ToUInt64($b, $p + 4)
                if ($s -lt $z -and ($s + $len) -gt $a) { $sum += ([math]::Min([decimal]($s + $len), [decimal]$z) - [math]::Max([decimal]$s, [decimal]$a)) }
            }
            $p += 20
        }
    }
    return $sum
}
if ((Overlap ([uint64]0x8B800000L) ([uint64]0x9B800000L)) -ne 0 -or (Overlap ([uint64]0x89480000L) ([uint64]0x89700000L)) -ne 0 -or (Overlap ([uint64]0x8B510000L) ([uint64]0x8B51A000L)) -ne 0) { Stop-Up 'RAM overlap with the modem carveout, rmtfs window or IPA firmware region' }
if ((Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\qcmpss\Parameters' -ErrorAction SilentlyContinue).IsBugCheckEnabled) { Stop-Up 'qcmpss would bugcheck on a modem fault' }
$pcv = ($hklm.OpenSubKey('SYSTEM\CurrentControlSet\Services\Q2QIPA\Parameters')).GetValue('PipeCfg')
if ((-join ($pcv | ForEach-Object { $_.ToString('x2') })) -ne '0500000600010e01050c0103') { Stop-Up 'PipeCfg is not the v4.9 value' }
if ([int]($hklm.OpenSubKey('SYSTEM\CurrentControlSet\Services\Q2QIPA\Parameters')).GetValue('disablePowerCollapse', 0) -ne 1) { Stop-Up 'disablePowerCollapse is not 1' }
$depDev = @(Q2qDev 'ACPI' 'Q2QD1A20' -PresentOnly)   # fast4
if ($depDev.Count -ne 1 -or $depDev[0].Status -ne 'OK' -or [Q2qCm]::Reg($depDev[0].InstanceId, 'Service') -ne 'qcmpss') { Stop-Up 'dependency node not started on qcmpss' }
$rmt = Join-Path $Root 'q2qrmtassign.sys'; $loadExe = Join-Path $Root 'q2qload.exe'
if ((Get-FileHash -LiteralPath $rmt -Algorithm SHA256).Hash -ne 'EB6160AC2191989A5317238E43691C1DBE4B094D51E13A9CC1A4EA35C40D78C5') { Stop-Up 'rmtfs assign driver hash' }
if ((Get-FileHash -LiteralPath $loadExe -Algorithm SHA256).Hash -ne '4A1251638698F54515FA71A974407B0AB55489610041B85B16ABF28FFD71C33B') { Stop-Up 'q2qload hash' }
# ---- 2b. EFS copies back to the Android-written golden set before anything is enabled (2026-11-26, persist boot 4 SFR
# fs_rmts_pm.c:1254 'Partition data not meant for this partition': copies the modem rewrote in earlier Windows boots stop being
# accepted after a generation or two, while every trial started from fresh partition copies). The set is staged from TWRP by
# persist-efs-golden.ps1 (C:\Q2qModem\efs-golden, golden.txt = SHA-256 + name). Hashes only; contents are never read out. ----
$gold = "$sysDrive\Q2qModem\efs-golden"; $gm = @{}
Note ("port: system drive=$sysDrive esp partition=$($script:espPart) glink=[$gFile] rfs store=[$store] stock rfs service=" + $(if ($null -eq $stockStart) { 'absent' } else { "start $stockStart" }) + " modem=[$fw] golden=[$gold]")
foreach ($l in (Get-Content -LiteralPath (Join-Path $gold 'golden.txt') -ErrorAction SilentlyContinue)) { if ($l -match '^([0-9A-F]{64}) golden-(fs1|fs2|fsg|fsc)\.bin$') { $gm[$matches[2]] = $matches[1] } }
if ($gm.Count -ne 4) { Stop-Up 'EFS golden set missing or incomplete (nothing enabled)' }
foreach ($n in 'fs1', 'fs2', 'fsg', 'fsc') {
    $src = Join-Path $gold ("golden-$n.bin"); $dst = Join-Path $store "bootmodem_$n"
    if ((Get-FileHash -LiteralPath $src -Algorithm SHA256 -ErrorAction SilentlyContinue).Hash -ne $gm[$n]) { Stop-Up "EFS golden $n hash differs (nothing enabled)" }
    try { Copy-Item -LiteralPath $src -Destination $dst -Force -ErrorAction Stop } catch { Stop-Up ("EFS golden $n copy failed: " + $_.Exception.GetType().Name + ' (nothing enabled)') }
    if ((Get-FileHash -LiteralPath $dst -Algorithm SHA256 -ErrorAction SilentlyContinue).Hash -ne $gm[$n]) { Stop-Up "EFS copy $n not verified after the restore (nothing enabled)" }
}
Note 'EFS copies restored from the Android-written golden set (4 files, hashes verified)'
# ---- 3. IPA: held disabled at boot; the store copy is the installed qcipa; enable and check ----
$ipa = @(Q2qDev 'ACPI' 'Q2QI1A6A')   # fast4
if ($ipa.Count -ne 1) { Stop-Up "IPA instances=$($ipa.Count)" }
$script:ipaId = $ipa[0].InstanceId
function IpaCode { [Q2qCm]::Problem($script:ipaId) }   # fast4
$ipaFixF = Join-Path $Root 'state\ipafix.txt'
if ((IpaCode) -ne 22) {
    # switcharm (d): the node was left enabled (ConfigFlags bit 0 clear) by a boot that ended between the enable and the write-back.
    # Nothing is started here (the IPA came up by itself, outside this script's order). The bit is put back for the next boot and
    # the marker is kept (it is not a failure of the modem path), at most twice in a row; otherwise the old stop.
    $cfB = -1; try { $kb = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey("SYSTEM\CurrentControlSet\Enum\$($script:ipaId)"); $cfB = [int]$kb.GetValue('ConfigFlags', 0); $kb.Close() } catch { }
    $fixN = 1; $pf = "$(Get-Content -LiteralPath $ipaFixF -Raw -ErrorAction SilentlyContinue)".Trim(); if ($pf -match '^[0-9]+$') { $fixN = [int]$pf + 1 }
    if ($cfB -ge 0 -and ($cfB -band 1) -eq 0 -and $fixN -le 2) {
        Note "IPA not held disabled at boot (problem $(IpaCode), ConfigFlags $cfB): repairing the flag for the next boot (repair $fixN in a row)"
        IpaDisableKeep
        $cfA = -1; try { $kb = [Microsoft.Win32.Registry]::LocalMachine.OpenSubKey("SYSTEM\CurrentControlSet\Enum\$($script:ipaId)"); $cfA = [int]$kb.GetValue('ConfigFlags', 0); $kb.Close() } catch { }
        if ($cfA -ge 0 -and ($cfA -band 1) -eq 1) {
            Set-Content -LiteralPath $ipaFixF -Value $fixN
            # a finished run: the early marker stays, it is not counted as unfinished, the modem is not started in this boot
            Note ('STOP IPA node was enabled at boot: ConfigFlags repaired, next-boot marker kept (present=' + $(if (MarkerPath) { Test-Path -LiteralPath (MarkerPath) } else { 'unknown' }) + '); data returns at the next boot')
            Remove-Item -LiteralPath (Join-Path $Root 'state\open.txt') -Force -ErrorAction SilentlyContinue
            try { Set-Content -LiteralPath (Join-Path $Root 'state\last-result.txt') -Value ("$(Get-Date -Format o) stop: IPA node was enabled at boot (ConfigFlags repaired, marker kept)") } catch { }
            exit 0
        }
        Note "IPA flag repair not verified (ConfigFlags $cfA)"
    }
    Stop-Up "IPA not held disabled at boot (problem $(IpaCode))"
}
Remove-Item -LiteralPath $ipaFixF -Force -ErrorAction SilentlyContinue   # held disabled at boot: the flag is right
$ver = [Q2qCm]::DriverVersion($script:ipaId)   # fast4
$imgFile = ((Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\Q2QIPA' -ErrorAction SilentlyContinue).ImagePath) -replace '^\\SystemRoot', $env:windir
$imgHash = if ($imgFile -and (Test-Path -LiteralPath $imgFile)) { (Get-FileHash -LiteralPath $imgFile -Algorithm SHA256).Hash } else { 'missing' }
$fwHere = if ($imgFile) { Test-Path -LiteralPath (Join-Path (Split-Path -Parent $imgFile) 'ipa_fws.elf') } else { $false }
Note "IPA driver version=$ver store=$($imgHash.Substring(0, 8)) fw-in-folder=$fwHere"
if ($ver -ne '1.0.3454.1105' -or -not $imgHash.StartsWith($wantQcipa) -or -not $fwHere) { Stop-Up "IPA package is not 1105 with qcipa $wantQcipa" }
if ([Q2qCm]::Problem($id) -ne 31) { Stop-Up 'AMSS no longer idle before the IPA enable' }
Note 'IPA: enabling'
$script:ipaEnabled = $true
$null = & pnputil.exe /enable-device "$($script:ipaId)" 2>&1
IpaDisableKeep   # switcharm (d): at once, not 12 s later (a restart or a switch in between left the node enabled for ever)
$ti = [Diagnostics.Stopwatch]::StartNew(); $ipaOk = $true
foreach ($mark in 1, 2, 4) {   # fast1: was 1, 2, 4, 8, 12 (63 of 63 logged runs were OK at +4 and stayed OK to +12); watched on during the AMSS watch
    while ($ti.Elapsed.TotalSeconds -lt $mark) { Start-Sleep -Milliseconds 200 }
    IpaDisableKeep -Quiet   # logs only if the bit was found clear again
    $c = IpaCode; $st = (Get-Service Q2QIPA -ErrorAction SilentlyContinue).Status
    if ($mark -ge 4 -and ($c -ne 0 -or "$st" -ne 'Running')) { $ipaOk = $false }
}
if (-not $ipaOk) { $null = & pnputil.exe /disable-device "$($script:ipaId)" 2>&1; Stop-Up "IPA not OK (problem $c, service $st); disabled again" }
Note 'IPA OK (problem 0, Q2QIPA Running at +4 s; fast1)'
IpaDisableKeep
# (rearm1 (a) early re-arm: moved to step 1b by switcharm)
# ---- 4. rmtfs window shared with MSS for this boot ----
$null = & sc.exe create Q2qRmtAssign type= kernel start= demand error= normal binPath= '\SystemRoot\Q2qDataUp\q2qrmtassign.sys' 2>&1
$null = & sc.exe config Q2qRmtAssign binPath= '\SystemRoot\Q2qDataUp\q2qrmtassign.sys' 2>&1
$null = & sc.exe start Q2qRmtAssign 2>&1
Start-Sleep -Milliseconds 800
$v = Get-ItemProperty 'HKLM:\SYSTEM\CurrentControlSet\Services\Q2qRmtAssign\Parameters' -ErrorAction SilentlyContinue
$stage = $v.Stage; $ret0 = $v.Ret0
$null = & sc.exe stop Q2qRmtAssign 2>&1; $null = & sc.exe delete Q2qRmtAssign 2>&1
Note ('assign Stage={0} Ret0=0x{1:x}' -f $stage, [uint64]$ret0)
if ($stage -ne 4 -or $ret0 -ne 0) { $null = & pnputil.exe /disable-device "$($script:ipaId)" 2>&1; Stop-Up 'rmtfs window assign failed; IPA disabled' }
# ---- 5. volatile AMSS configuration (lost at reboot: the modem cannot start in a later boot without this script) ----
$vol = [Microsoft.Win32.RegistryOptions]::Volatile; $rw = [Microsoft.Win32.RegistryKeyPermissionCheck]::ReadWriteSubTree
$rk = $hklm.OpenSubKey('SYSTEM\CurrentControlSet\Services\qcmpss\Parameters', $true)
if ([int]$rk.GetValue('AMSSRestartEnabled', 1) -ne 0) { $rk.SetValue('AMSSRestartEnabled', 0, [Microsoft.Win32.RegistryValueKind]::DWord) }   # no SSR restart loop
$rk.Close()
$k = $hklm.OpenSubKey($driverPath, $true).CreateSubKey('AMSS', $rw, $vol)
$k.SetValue('ImagePath', $mbn, [Microsoft.Win32.RegistryValueKind]::String)
$k.SetValue('RPE_RestartingClientList', [string[]]@('{2eaf5c83-4fa9-49b3-a247-bfdd66e5655b}', '{58BAB996-0512-470B-B731-E4F71D47A790}'), [Microsoft.Win32.RegistryValueKind]::MultiString)
$k.SetValue('Interfaces', [string[]]@('{107A41BF-EB76-4FB8-A567-E7EF56968BBE}', '{E2EB84C1-4068-4994-A48F-F3AC0D38DC29}', '{F9D15453-8335-434c-AA72-FCD925F135F3}'), [Microsoft.Win32.RegistryValueKind]::MultiString)
$k.SetValue('SHUT', 1, [Microsoft.Win32.RegistryValueKind]::DWord)
$k.SetValue('IgnoreWdogEnabled', 1, [Microsoft.Win32.RegistryValueKind]::DWord)
$k.SetValue('UefiLoadedSubsysDetectionStatus', 1, [Microsoft.Win32.RegistryValueKind]::DWord)
$k.Close()
$dev = $hklm.OpenSubKey($devPath, $true)
$res = $dev.CreateSubKey('Resources', $rw, $vol); $res.SetValue('BinaryPath', $rams, [Microsoft.Win32.RegistryValueKind]::String); $res.Close()
$map = $dev.CreateSubKey('Mappings', $rw, $vol); $map.SetValue('PathMappingKeyName', 'Default', [Microsoft.Win32.RegistryValueKind]::String)
$tftp = $map.CreateSubKey('TFTP', $rw, $vol); $def = $tftp.CreateSubKey('Default', $rw, $vol)
$sha = [System.Security.Cryptography.SHA256]::Create(); $count = 0
foreach ($f in $files) {
    $remote = '\rfs\msm\mpss\readonly\firmware\image\' + $f.FullName.Substring("$fw\image\".Length)
    $name = -join ($sha.ComputeHash([Text.Encoding]::UTF8.GetBytes($remote)) | ForEach-Object { $_.ToString('x2') })
    $e = $def.CreateSubKey($name, $rw, $vol); $e.SetValue('Remote', $remote, [Microsoft.Win32.RegistryValueKind]::String); $e.SetValue('Local', $f.FullName, [Microsoft.Win32.RegistryValueKind]::String); $e.Close(); $count++
}
$def.Close(); $tftp.Close(); $map.Close(); $dev.Close()
Note "volatile AMSS configuration, Resources and $count TFTP mappings"
# ---- 5c. 2026-11-26 (persist boots 1-8): the modem start is held until up 100 s, the timing of every trial (ipa86-ipa107 started
# AMSS at up ~100). From the ONSTART task the service reached the start at up 66.7-69.1 and 5 of those 7 boots failed at AMSS +4 s
# with fs_rmts_pm.c:1254 'Partition data not meant for this partition' even from the Android EFS set (boots 5-6, 8); the two good
# boots started latest (69.1, 71.2). The volatile configuration above stays as it is meanwhile; nothing else waits. ----
# 2026-11-27 (early1): the hold is read from dataup.cfg `MinUp=<s>` (default 100 = unchanged behaviour). Persist boots 9-10
# showed the timing was not the cause (boot 9 failed WITH the hold at BelowNormal; boot 10 succeeded once the task ran at Normal
# priority), so early1 tests MinUp=0 (start as soon as the setup above is done) with the Normal-priority + memory-load recipe.
$minUp = 100; if ("$($cfg['MinUp'])" -match '^[0-9]{1,3}$') { $minUp = [int]$cfg['MinUp'] }
Note "AMSS start hold: MinUp=$minUp"
if ((Up) -lt $minUp) { Note ("AMSS start held until up $minUp (trials' timing)"); while ((Up) -lt $minUp) { Start-Sleep -Milliseconds 500 } }
if ([Q2qCm]::Problem($id) -ne 31) { Stop-Up 'AMSS no longer idle before its start' }
# ---- 6. memory load around the modem start (H1: the HW-key EFS draw needs AP DDR load while the modem opens its EFS) ----
# 2026-11-26 (persist boot 2: AMSS problem 43 between +5 and +10 s, 2-7 s after the abrupt load stop, as the RF fault
# rflm_qlnk_rf_event_intf.c:1748 of ipa90/ipa98): q2qload v2 with a gradual tail, after the 4 s at 8 threads one thread stops
# every 1 s (tail=8000), so the load ends at AMSS ~+11 s instead of all at once at +3 s (the ipa103 design).
# REVERTED after persist boots 3-5: with the tail the load runs through the modem's EFS read and every such boot failed at
# AMSS +4 s with fs_rmts_pm.c:1254 'Partition data not meant for this partition', also from the Android copies (boot 5).
# Back to the proven 4 s at 8 threads (boots 1-2, all trials); q2qload v2 without tail= runs exactly like v1.
$loadLog = Join-Path $logDir 'load.txt'
if (Test-Path -LiteralPath $loadLog) { Remove-Item -LiteralPath $loadLog -Force }
$lp = Start-Process -FilePath $loadExe -ArgumentList @("`"$loadLog`"", 'copy', '8', '64', '4000') -PassThru -WindowStyle Hidden
try { Note ('load process priority class=' + $lp.PriorityClass) } catch { }
$lsw = [Diagnostics.Stopwatch]::StartNew(); $ls = @()
while ($lsw.Elapsed.TotalSeconds -lt 15) { $ls = @(Get-Content -LiteralPath $loadLog -ErrorAction SilentlyContinue | Where-Object { $_ -match 'q2qload (start|error)' }); if ($ls.Count) { break }; Start-Sleep -Milliseconds 20 }
if ($ls.Count -ne 1 -or $ls[0] -notmatch '^up ([0-9]+\.[0-9]+) q2qload start') { try { if (-not $lp.HasExited) { $lp.Kill() } } catch { }; Stop-Up 'memory load did not start: modem not started (a start without the load draws the bad EFS mode)' }
$t0up = [double]$matches[1]
while (([double]([uint32][Environment]::TickCount) / 1000.0) -lt ($t0up + 1.0)) { Start-Sleep -Milliseconds 10 }
Note 'AMSS: starting (1 s after the load start)'
$null = Start-Process -FilePath "$env:windir\System32\pnputil.exe" -ArgumentList @('/restart-device', "`"$id`"") -PassThru -WindowStyle Hidden
# ---- 7. watch: AMSS problem 0 for 60 s; nothing is restarted on a failure ----
$t0 = [Diagnostics.Stopwatch]::StartNew(); $ok = $true; $last = $null
foreach ($mark in 2, 5, 10, 15, 20, 30, 40, 50, 60) {
    while ($t0.Elapsed.TotalSeconds -lt $mark) { Start-Sleep -Milliseconds 250 }
    $c = [Q2qCm]::Problem($id); $last = $c
    if ($mark -ge 5 -and $c -ne 0) { $ok = $false; Note "AMSS problem $c at +$mark s"; break }
    if ($mark -le 10 -and -not $script:ipaLate) { $ic = IpaCode; if ($ic -ne 0) { $script:ipaLate = $true; Note "IPA problem $ic at AMSS +$mark s (fast1: the +8/+12 s IPA checks moved here, journal only)" } }
}
$lx = $lp.WaitForExit(30000); if (-not $lx) { try { $lp.Kill() } catch { } }
foreach ($l in @(Get-Content -LiteralPath $loadLog -ErrorAction SilentlyContinue | Where-Object { $_ -match 'stop|exit|error' })) { Note ('load: ' + $l) }
# 2026-12-09 fast2 (cel; esim1 2026-12-09: one AMSS problem 43 at +10 s left every later boot without data until the marker was
# re-armed by hand from TWRP): ONE variable, the marker after a MODEM failure. The marker is kept armed for the next boot, which
# simply tries again, up to 3 failed boots in a row (state\amssfail.txt, cleared by a run that ends ok); from the 4th the old
# fail-safe applies (marker removed, next boots plain). Nothing else changes: the modem is still not restarted in this boot.
if (-not $ok) {
    $ff = Join-Path $Root 'state\amssfail.txt'; $nf = 0
    try { $nf = [int]("$(Get-Content -LiteralPath $ff -Raw -ErrorAction SilentlyContinue)".Trim()) } catch { $nf = 0 }
    $nf++; try { Set-Content -LiteralPath $ff -Value $nf } catch { }
    if ($nf -le 3) {
        $script:earlyArmed = $false
        Note ("modem failed (problem $last), failed boot $nf/3 in a row: next-boot marker kept armed=" + (MarkerArm))
        Stop-Up "modem failed (problem $last): left down in this boot, the next boot retries ($nf/3)"
    }
    Stop-Up "modem failed (problem $last) $nf boots in a row: left down, marker NOT re-armed (next boots stay plain)"
}
Note 'AMSS OK for 60 s'
# ---- 8. re-arm the one-shot UEFI marker for the next boot (only after a good bring-up) ----
try {
    $mk = Join-Path $espRoot 'q2q\ipa-pil.once'
    if (-not (Test-Path -LiteralPath $mk)) { $fs = [System.IO.File]::Open($mk, 'CreateNew', 'Write', 'None'); $b = [System.Text.Encoding]::ASCII.GetBytes("q2q-ipa-pil`n"); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close() }
    try { [void][Q2qCm]::FlushVolume($espRoot) } catch { }
    Note ('next-boot marker armed=' + (Test-Path -LiteralPath $mk))
} catch { Note ('marker re-arm failed (next boot stays plain): ' + $_.Exception.GetType().Name) }
$script:earlyArmed = $false
Remove-Item -LiteralPath (Join-Path $Root 'state\open.txt') -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath (Join-Path $Root 'state\recover.txt') -Force -ErrorAction SilentlyContinue
Remove-Item -LiteralPath (Join-Path $Root 'state\amssfail.txt') -Force -ErrorAction SilentlyContinue
Set-Content -LiteralPath (Join-Path $Root 'state\last-result.txt') -Value ("$(Get-Date -Format o) ok")
Note 'done'
exit 0

# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCCwYdCMn12lqmGD
# RDmhQyBBExrskMQkEdAfzsT9nFBm66CCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCBAkaNcpH2rkLELlEZBfSa3ak6AK4C3EG0RT60MaS1YvjANBgkqhkiG
# 9w0BAQEFAASCAYBMrGUmln9VOhBaLuwCj0yahw7mbtQ86+/oXOwl+qoGGHys5YYD
# amNoUteW7p/I6+qsNfFTu2Y+fDINOv6d7mgNC20ZCMnlhwceFpGGwVBeXbodF4S5
# GgiRRmsG+FrzX1hs+UudAvFQ1phpO4oC5R6YN8YmmCI9RARxDxLrVjvlV9dAtTtq
# qTcXKOMKuNG9/zQlq1FrLDUv/zNb9fDHfoanEHu5ubnn6ZvU0CBo3zTU7Ue8D5bZ
# j8sKk272pNbyIwDLGGkW1OSCpi9I2KIw2c+gxVO7LscyoiltaWj4CybUAYiKHs1s
# hadUT42Pn+ixn5d3g2tskalxJ8MuT7mQEcSJhZexW6OZ/CebgXaWOhgJvuxCLK+n
# JPdTiGxhos08bkE/v1e62eCudFIgVoMnctt/XZm7o/sEaa27Qv0PbT8zndA3yZLc
# XJwdY6rCz1TWapvRunlmqqyr4og90AThiQpBdeFUT80HwRGhoLWnoR0heFhOSCk7
# /6wyGo47at3MzEo=
# SIG # End signature block
