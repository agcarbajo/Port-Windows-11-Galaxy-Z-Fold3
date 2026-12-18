# q2qdpxdaily (2026-12-03, kit build/q2q-usbcvideo-kit-daily1-20261203, scripts/build_q2q_usbcvideo_kit_daily1.py): the DAILY
# runtime half of the USB-C DisplayPort output (DP alt mode -> external monitor as VidPN child 2 of the KMD wddm136port_h4r6).
# Runs at every boot as SYSTEM (scheduled task q2q\DpxDaily, boot trigger) from C:\Windows\Q2qDpxDaily. It replaces the runtime
# part of the trial hooks pdl15-pdl22 (hook-pdl22/pdl22.ps1) and nothing else:
#  1. rails: PM8350 L1 / L6 read with the read-only probe q2ql1probe.sys (cc1848f7: qcspmi read IOCTL only, the l1p1 method; the
#     audited qcspmi 214f60fb must be the running driver). Only when both are READY in range is the VOLATILE
#     Services\Q2qA660Pnp\Parameters\DpxIn\DpxRails = 1 set. Without it the KMD poll thread stops before its first QMP read
#     (rail L1 off = no QMP access). Retried while the xHCI is in D0 until up 600 s (the KMD waits about 600 s for DpxRails);
#     never proven -> logged, the script ends, no external video in this boot (inner and cover displays unaffected).
#  2. DpxRot: the inner panel orientation (CCD set with the latest Timestamp, 00\00 Rotation 1..4 -> 0..3) in the volatile DpxIn,
#     on change, every 2 s while the external monitor is up (the KMD reads it only for the clone flips, every 250 ms, and
#     re-applies a changed value by itself); nothing is read while no external monitor is up.
#  3. power: while the external monitor is up (Q2qLive AltState 8 and AltHpd 1, the KMD's own HPD test) a power request
#     (display, system, execution) keeps the phone out of modern standby (pdl11: Idle Timeout standby with the DP link up; resume
#     with the link up is untested). Released at the unplug. No keep-awake without an external monitor.
# Not done here: alt mode (q2qbatt 0.3.11 starts the PD init + alt mode at load, off only with Device Parameters\Q2qAltOff = 1;
# Q2qAltMode and the volatile Q2qAltTrial of the hooks are no longer read), DpxChild (persistent, set offline), any watchdog,
# TWRP staging or restart. Kill switch: C:\Windows\Q2qDpxDaily\disabled (the revert writes it).
# Log: C:\Windows\Q2qDpxDaily\log\dpxdaily.log, state changes only, rotated at 128 KiB (dpxdaily.1.log).
# 2026-12-17 ev16 (scripts/derive/make_dpxdaily_ev16.py): the camera/UDC-opt-in WDDM 2.4 KMD h4r6e11tp2cam CDBDE296 is a known DpxIn reader.
# 2026-12-17 ev15 (scripts/derive/make_dpxdaily_ev15.py): the WDDM 2.4 GPU-temp KMD h4r6e11tp2 96F293EB is a known DpxIn reader.
# 2026-12-16 ev13 (scripts/derive/make_dpxdaily_ev13.py): the candidate KMDs h4r6e10 684860D4 and h4r6e11 EA9925F1 are known DpxIn readers.
# 2026-12-15 ev10 (scripts/derive/make_dpxdaily_ev10.py): the candidate KMD h4r6e8 F3031B31 is a known DpxIn reader.
# 2026-12-15 ev9 (scripts/derive/make_dpxdaily_ev9.py): the candidate KMD h4r6e7 D09CF176 is a known DpxIn reader.
# 2026-12-15 ev8 (scripts/derive/make_dpxdaily_ev8.py): the candidate KMD h4r6e6 D1AF1E68 is a known DpxIn reader.
# 2026-12-15 ev7 (scripts/derive/make_dpxdaily_ev7.py): the candidate KMD h4r6e5 F4809C64 is a known DpxIn reader; extlog.log also
#     carries the other Ext* / Int* values of the KMD's Live key and q2qbatt's Alt*Ms / AltFastTicks (hot-plug timeline).
# 2026-12-15 ev6 (scripts/derive/make_dpxdaily_ev6.py): the candidate KMD h4r6e4 8A10D7CC is a known DpxIn reader.
# 2026-12-15 ev5 (scripts/derive/make_dpxdaily_ev5.py): the candidate KMD h4r6e3 6B43C4F5 is a known DpxIn reader.
# 2026-12-15 ev4 (scripts/derive/make_dpxdaily_ev4.py): the candidate KMD h4r6e2 1EF1E065 is a known DpxIn reader; while the
#     monitor is up, the KMD's external-path values (Services\Q2qA660Pnp\Live Ext*) go to log\extlog.log every 2 s.
# 2026-12-15 ev3 (scripts/derive/make_dpxdaily_ev3.py): the candidate KMD h4r6e1 65C55D85 is a known DpxIn reader; pdlog logs
#     q2qbatt 0.3.23's PD source-capability / PDO request state (PdoState .. Pdo4).
# 2026-12-15 ev2 (scripts/derive/make_dpxdaily_ev2.py): the daily KMD h4r6cv2bo 70A58031 is a known DpxIn reader.
# 2026-12-06 ev1 (scripts/derive/make_dpxdaily_ev1.py): waits on a change notification of the Q2qLive key (q2qbatt >= 0.3.19
#     writes it only on a change) instead of 0.5 / 1 / 2 s sleeps; idle without an external monitor: up to 30 s per wait.
# 2026-12-04 (pdlog): 4. a persistent, READ-ONLY log of every USB-C / PD / alt-mode / charger state CHANGE seen in q2qbatt's
#     volatile Q2qLive (VBS0, + BAT0 current/voltage as context): C:\Windows\Q2qDpxDaily\log\pdlog.log, rotated at 512 KiB
#     (pdlog.1.log). Polled every 0.5 s while something is on the USB-C port, 1 s otherwise; a line only when a state field
#     changes; pure counter changes (latched charger interrupts, bus errors) at most one line per 5 s. Runs in every path of
#     this script except the mutex and the kill switch (also while waiting for the rails and when the DP part does nothing).
#     Own kill switch: C:\Windows\Q2qDpxDaily\pdlog-disabled. Reads registry only; writes nothing but its log.
$ErrorActionPreference = 'Continue'
$dir = $PSScriptRoot
$logDir = Join-Path $dir 'log'
$log = Join-Path $logDir 'dpxdaily.log'
$KmdOk = @('F1077F64F37AEA3D23A92D1E1C5F775A0FA08B74B7F7CDB43DDC742132226601',   # h4r6: reads DpxIn\DpxRails (wait) and DpxRot (clone)
           'D5F87FF029E32F18FAFF36E4E8AEF7A08CB924306D5DC242B7551D1C6620BA77',   # h4r6ab (2026-12-03): h4r6 + animation boost, same DpxIn contract
           '76724CC2EF57930CEA60D12DA76CAC71BFDCF4D77553CC10CF5D80B108989000',   # h4r6it2 (2026-12-03): h4r6ab + idle tick, same DpxIn contract
           '6C0623E6D97A2D125A484B5AE3A7DFD7E97D87186B3CED6760E9E1AA26390F25',   # h4r6cv (2026-12-06): h4r6it2 + fold poll / Live key / Q2qFoldKeep, same DpxIn contract
           '7BBDF2C80631F7126634AFCB5F486EAA2E370B40EAAC84C9C5E35EF06C128086',   # h4r6cv2 (2026-12-06): h4r6cv + cover brightness owned by q2qfold folded, same DpxIn contract
           '70A58031D4D4973A87499C81774591A694A1ED63903491D74BD4B6D4707E6E32',   # h4r6cv2bo (2026-12-09): h4r6cv2 + 768 MiB BO limit, same DpxIn contract
           '65C55D857234CA7F4EA4D6D06A6D3495DF00B91D35CB17890C7013C220F4C55F',   # h4r6e1 (2026-12-15): h4r6cv2bo + E1 external direct scanout, same DpxIn contract
           '1EF1E065F46D14B6B3673BFEBB0DFD97F6C0DF1C2019C0D016CB95098C982D4F',   # h4r6e2 (2026-12-15): h4r6e1 + EDID modes, hardware vsync, stats in Services\Q2qA660Pnp\Live, same DpxIn contract
           '6B43C4F50766503B422C47AE572A78B5866BA56EA0DDF14A56DEC64DF4B83EE6',   # h4r6e3 (2026-12-15): h4r6e2 + EDID block 0 / CEA modes in the range limits, same DpxIn contract
           '8A10D7CCCB74C279DEECCA850704EBAF53F3AA97AC475B585BFFA18B30B37266',   # h4r6e4 (2026-12-15): h4r6e3 + source-2 period fix, mode-change rows, Q2qExtForceHz, same DpxIn contract
           'F4809C64E1C16B91F41D07F3C268DC93B21BF156A2AE5848135219A032735289',   # h4r6e5 (2026-12-15): h4r6e4 + mode-change trace, hot-plug timeline, shorter hand-offs, cadence counters, same DpxIn contract
           'D1AF1E68FFA326F81252FFFDAD230C5A324A21E726F68E0A2A824B38B3745F54',   # h4r6e6 (2026-12-15): h4r6e5 + highest rate by default, vsync lock, latch hold, same DpxIn contract
           'D09CF1766BAE614DF8005BE0463C933A3FE318DAD193E1049879EB517F245630',   # h4r6e7 (2026-12-15): h4r6e6 + vsync lock fix, fast present path, priority 20, same DpxIn contract
           'F3031B31221F245AA7C60FE71B39435755F7249357F96E11FEA065C679529770',   # h4r6e8 (2026-12-15): h4r6e7 + every mode with the highest rate preferred, scaling on target 2, same DpxIn contract
           '684860D488CFB355CDB7D9061C8FE7230A5ACDFB11DA3C0435DE440A6FDD4E37',   # h4r6e10 (2026-12-16): h4r6e8 + non-identity scaling cofunc modes, deduplicated 1080p120, nearest-Hz commit fallback, ModeIdx link retrain, same DpxIn contract
           'EA9925F1F5FCFED86FD78C53B9BF009C28C261E8CF5DE74B61F000D06BFA971B',   # h4r6e11 (2026-12-16): h4r6e10 + decoupled VidPnSourceId->VidPnTargetId routing, 1:1 DMA0 geometry, CEA SVD dedup, opt-in Q2qExtSim, same DpxIn contract
           '96F293EB44BBAF298E0DA55E20189C686228E6907F36D066BCA22654072A9952',   # h4r6e11tp2 (2026-12-17): h4r6e11 + WDDM 2.4 GPU temp/clock in Task Manager (UpdateMonitorLinkInfo + MPO disable-planes flip + ADAPTERPERFDATA/NODEPERFDATA/GPUVERSION), same DpxIn contract
           'CDBDE296DD68F52F4521170FD7303694A584B8B43BD835E9EB8753EC0CAD19E3')   # h4r6e11tp2cam (2026-12-17): h4r6e11tp2 + opt-in Q2qAvsChild (VIDEO\QCOM_AVStream_8350) + opt-in Q2qUdcMask (Inner OLED DSI0 self-mask), same DpxIn contract
$ProbeSha = 'CC1848F7B26980EA2277E62E9F7A434147937B91FCC89191A06B02EC13D38361'
$AuditedSpmi = '214F60FB300BE751F708A11A954248680B1CA5A644D449648A29568BF521D888'
$RailsUntil = 600
$pkPath = 'SYSTEM\CurrentControlSet\Services\Q2qA660Pnp\Parameters'
$liveKey = 'SYSTEM\CurrentControlSet\Enum\ACPI\Q2QC0B02\1\Device Parameters\Q2qLive'
$hk = [Microsoft.Win32.Registry]::LocalMachine
function Up { [math]::Round([uint32][Environment]::TickCount / 1000.0, 1) }
function Note($t) {
    try {
        if (-not (Test-Path -LiteralPath $logDir)) { New-Item -ItemType Directory -Force $logDir | Out-Null }
        if ((Test-Path -LiteralPath $log) -and (Get-Item -LiteralPath $log).Length -gt 131072) { Move-Item -LiteralPath $log -Destination (Join-Path $logDir 'dpxdaily.1.log') -Force }
        $line = (Get-Date -Format o) + ' up ' + (Up) + ' ' + $t + "`r`n"
        $fs = [System.IO.File]::Open($log, 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close()
    } catch { }
}
function FH($p) { if (Test-Path -LiteralPath $p) { (Get-FileHash -LiteralPath $p -Algorithm SHA256).Hash } else { 'missing' } }
function RegV($path, $name) { try { $k = $hk.OpenSubKey($path); if (-not $k) { return $null }; $v = $k.GetValue($name); $k.Close(); return $v } catch { return $null } }
# ev1 (2026-12-06): wait for a change of q2qbatt's Q2qLive (written only on a change since q2qbatt 0.3.19) instead of sleeping
$script:evOk = $false
try {
    Add-Type -ErrorAction Stop -TypeDefinition @'
using System; using System.Runtime.InteropServices; using System.Threading;
public static class Q2qLiveWait {
  [DllImport("advapi32.dll", CharSet = CharSet.Unicode)] static extern int RegOpenKeyEx(UIntPtr k, string s, int o, int sam, out UIntPtr r);
  [DllImport("advapi32.dll")] static extern int RegNotifyChangeKeyValue(UIntPtr k, bool sub, int filter, IntPtr ev, bool async);
  [DllImport("advapi32.dll")] static extern int RegCloseKey(UIntPtr k);
  static UIntPtr K = UIntPtr.Zero; static AutoResetEvent E = new AutoResetEvent(false); static bool Armed;
  public static int Fails;
  static void Drop() { if (K != UIntPtr.Zero) RegCloseKey(K); K = UIntPtr.Zero; Armed = false; Fails++; }
  // 1 = the key changed, 0 = timeout, -1 = no notification possible (the caller sleeps instead)
  public static int Wait(string sub, int ms) {
    if (ms <= 0) return 0;
    if (K == UIntPtr.Zero && RegOpenKeyEx(new UIntPtr(0x80000002u), sub, 0, 0x20019, out K) != 0) { K = UIntPtr.Zero; Fails++; return -1; }
    if (!Armed) {
      if (RegNotifyChangeKeyValue(K, false, 4, E.SafeWaitHandle.DangerousGetHandle(), true) != 0) { Drop(); return -1; }
      Armed = true;
    }
    if (!E.WaitOne(ms)) return 0;
    Armed = false;
    return 1;
  }
}
'@
    $script:evOk = $true
} catch { }

# ---- 4. pdlog: persistent change log of q2qbatt's Q2qLive (read only) ----
$pdLog = Join-Path $logDir 'pdlog.log'
$pdOff = Test-Path -LiteralPath (Join-Path $dir 'pdlog-disabled')
# state fields (any change = a line); register values printed in hex
$pdState = @('CcStat', 'CcStatus0', 'OtgOn', 'Chgin', 'ChgIntOk', 'Cnfg00', 'Cnfg02', 'Cnfg09', 'Dtls00', 'Dtls02', 'BcStatus',
             'PdStatus0', 'PdStatus1', 'PdMsgHist', 'SinkDfp', 'SinkIdN', 'AltState', 'AltErr', 'AltHpd', 'AltPin', 'AltKeep',
             'HrCount', 'OtgHi', 'IlimOurs', 'IlimHub', 'IlimSet', 'IlimRestore', 'VbusOnCount', 'VbusOffCount', 'OffReason',
             'OnTries', 'RecoverCount', 'ComUsbTx', 'ChgIntAcc',
             'PdoState', 'PdoErr', 'PdoCaps', 'PdoCur', 'PdoPos', 'PdoMv', 'PdoMa', 'PdoIlim', 'PdoOurs', 'PdoSet', 'PdoDrop', 'PdoLost',
             'PdoReqTx', 'PdoRes', 'PdoHot', 'PdoOff', 'Pdo1', 'Pdo2', 'Pdo3', 'Pdo4')   # ev3: q2qbatt 0.3.23 pd9v
$pdHex = @('CcStatus0', 'ChgIntOk', 'Cnfg00', 'Cnfg02', 'Cnfg09', 'Dtls00', 'Dtls02', 'BcStatus', 'PdStatus0', 'PdStatus1', 'PdMsgHist', 'ChgIntAcc', 'ChgInt', 'PdoCaps', 'PdoIlim', 'PdoRes', 'Pdo1', 'Pdo2', 'Pdo3', 'Pdo4')
# counters (change alone = at most one line per 5 s)
$pdCount = @('ChgIntN', 'BypIN', 'ChginIN', 'AiclIN', 'BypDtlsPolls', 'Errors')
$script:pdLastState = $null; $script:pdLastCount = $null; $script:pdCountAt = 0.0; $script:pdActive = $false
$script:pdBatKey = $null; $script:pdBatTry = -100.0; $script:pdLines = 0
function PdU32($v) { if ($null -eq $v) { return $null }; return [BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$v), 0) }
function PdFmt($k, $name) {
    $v = $null; try { $v = $k.GetValue($name) } catch { }
    if ($null -eq $v) { return "$name=-" }
    $u = PdU32 $v
    if ($u -eq 4294967295) { return "$name=FAIL" }
    if ($pdHex -contains $name) { return ('{0}=0x{1:X2}' -f $name, $u) }
    return "$name=$u"
}
function PdWrite($t) {
    try {
        if (-not (Test-Path -LiteralPath $logDir)) { New-Item -ItemType Directory -Force $logDir | Out-Null }
        if ((Test-Path -LiteralPath $pdLog) -and (Get-Item -LiteralPath $pdLog).Length -gt 524288) { Move-Item -LiteralPath $pdLog -Destination (Join-Path $logDir 'pdlog.1.log') -Force }
        $line = (Get-Date -Format o) + ' up ' + (Up) + ' ' + $t + "`r`n"
        $fs = [System.IO.File]::Open($pdLog, 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close()
        $script:pdLines++
    } catch { }
}
function PdBat {
    # BAT0 (ACPI\Q2QC0B01\<instance>) Q2qLive: fuel-gauge current / voltage / SOC as context (BAT0 refreshes every 15 s)
    if (-not $script:pdBatKey -and (Up) -ge $script:pdBatTry + 30) {
        $script:pdBatTry = (Up)
        try { $e = $hk.OpenSubKey('SYSTEM\CurrentControlSet\Enum\ACPI\Q2QC0B01'); if ($e) { foreach ($n in $e.GetSubKeyNames()) { $p = "SYSTEM\CurrentControlSet\Enum\ACPI\Q2QC0B01\$n\Device Parameters\Q2qLive"; $t = $hk.OpenSubKey($p); if ($t) { $t.Close(); $script:pdBatKey = $p; break } } ; $e.Close() } } catch { }
    }
    if (-not $script:pdBatKey) { return 'bat=-' }
    try {
        $k = $hk.OpenSubKey($script:pdBatKey); if (-not $k) { return 'bat=-' }
        $cur = $k.GetValue('FgCurrent_mA'); $mv = $k.GetValue('FgVcell_mV'); $soc = $k.GetValue('FgSoc_0p1pct'); $ps = $k.GetValue('PowerState'); $k.Close()
        return ('bat cur={0}mA vcell={1}mV soc={2} ps={3}' -f $(if ($null -ne $cur) { [int]$cur } else { '-' }), $mv, $soc, $ps)
    } catch { return 'bat=-' }
}
function PdLog {
    if ($pdOff) { return }
    try {
        $k = $hk.OpenSubKey($liveKey)
        if (-not $k) { if ($script:pdLastState -ne 'absent') { $script:pdLastState = 'absent'; PdWrite 'pd Q2qLive absent (q2qbatt VBS0 not running)' }; $script:pdActive = $false; return }
        # cheap per poll: raw values only (no formatting, no function calls); formatted only when a line is written
        $sv = foreach ($n in $pdState) { $k.GetValue($n) }
        $cv = foreach ($n in $pdCount) { $k.GetValue($n) }
        $s = $sv -join ','; $c = $cv -join ','
        $script:pdActive = (($null -ne $sv[0] -and $sv[0] -ne 0) -or $sv[2] -eq 1 -or $sv[3] -eq 1)   # CcStat, OtgOn, Chgin
        if ($s -eq $script:pdLastState -and ($c -eq $script:pdLastCount -or (Up) -lt $script:pdCountAt + 5)) { $k.Close(); return }
        $fs = (($pdState | ForEach-Object { PdFmt $k $_ }) -join ' '); $fc = (($pdCount | ForEach-Object { PdFmt $k $_ }) -join ' ')
        $ctx = (PdFmt $k 'ChgInt') + ' ' + (PdFmt $k 'Soc_pct')
        $k.Close()
        $first = ($null -eq $script:pdLastState -or $script:pdLastState -eq 'absent')
        $why = ''
        if ($s -ne $script:pdLastState) { $why = $(if ($first) { 'pd snapshot' } else { 'pd change' }) }
        elseif ($c -ne $script:pdLastCount -and (Up) -ge $script:pdCountAt + 5) { $why = 'pd counters' }
        if ($why) {
            PdWrite "$why | $fs | $fc | $ctx | $(PdBat)"
            $script:pdLastState = $s; $script:pdLastCount = $c; $script:pdCountAt = (Up)
        }
    } catch { }
}
function PdWait($sec, $wake) {
    # sleep $sec seconds, logging Q2qLive changes meanwhile; ev1: woken by a change of the key (fallback: 0.5 / 1 s steps);
    # with $wake, return right after the first change (the caller re-checks the monitor state)
    $end = (Up) + $sec
    while ((Up) -lt $end) {
        PdLog
        $r = -1
        if ($script:evOk) { $r = [Q2qLiveWait]::Wait($liveKey, [int][math]::Max(0, [math]::Min(30000, ($end - (Up)) * 1000))) }
        if ($r -lt 0) { Start-Sleep -Milliseconds $(if ($script:pdActive) { 500 } else { 1000 }) }
        elseif ($r -eq 1) { if ($script:pdActive) { Start-Sleep -Milliseconds 100 }; if ($wake) { PdLog; return } }
    }
}
# ev4: the KMD's external-path values (h4r6e2: Services\Q2qA660Pnp\Live Ext*), one line per call (2 s while the monitor is up)
$extLog = Join-Path $logDir 'extlog.log'
$extNames = @('ExtUp', 'ExtW', 'ExtH', 'ExtKhz', 'ExtHzX100', 'ExtModes', 'ExtRate', 'ExtLanes', 'ExtFlips', 'ExtEflips', 'ExtHwFrames', 'ExtHw',
              'ExtDirect', 'ExtStaged', 'ExtAdopted', 'ExtAdoptFails', 'ExtForced', 'ExtLatAvgUs', 'ExtLatMaxUs')
function ExtLog {
    if ($pdOff) { return }
    try {
        $k = $hk.OpenSubKey('SYSTEM\CurrentControlSet\Services\Q2qA660Pnp\Live'); if (-not $k) { return }
        $names = @($extNames) + @($k.GetValueNames() | Where-Object { ($_ -like 'Ext*' -or $_ -like 'Int*') -and $extNames -notcontains $_ })   # ev7
        $t = (($names | ForEach-Object { $v = $k.GetValue($_); "$_=" + $(if ($null -eq $v) { '-' } else { PdU32 $v }) }) -join ' ')
        $k.Close()
        $q = $hk.OpenSubKey($liveKey)   # ev7: q2qbatt's hot-plug times (0.3.24)
        if ($q) { $t += ' |' + ((@($q.GetValueNames() | Where-Object { $_ -like 'Alt*Ms' -or $_ -eq 'AltFastTicks' }) | ForEach-Object { ' ' + $_ + '=' + (PdU32 $q.GetValue($_)) }) -join ''); $q.Close() }
        if (-not (Test-Path -LiteralPath $logDir)) { New-Item -ItemType Directory -Force $logDir | Out-Null }
        if ((Test-Path -LiteralPath $extLog) -and (Get-Item -LiteralPath $extLog).Length -gt 1048576) { Move-Item -LiteralPath $extLog -Destination (Join-Path $logDir 'extlog.1.log') -Force }
        $line = (Get-Date -Format o) + ' up ' + (Up) + ' ext | ' + $t + "`r`n"
        $fs = [System.IO.File]::Open($extLog, 'Append', 'Write', 'Read'); $b = [System.Text.Encoding]::UTF8.GetBytes($line); $fs.Write($b, 0, $b.Length); $fs.Flush($true); $fs.Close()
    } catch { }
}
function PdOnly($why) {
    # the DP part does nothing in this boot: keep only the change log (until the kill switch)
    Note "$why; pdlog continues"
    if ($pdOff) { exit 0 }
    while (-not (Test-Path -LiteralPath (Join-Path $dir 'disabled'))) { PdWait 5 }
    exit 0
}

# ---- one instance per boot; kill switch; only with the external child and a known DpxIn reader ----
$mx = New-Object System.Threading.Mutex($false, 'Global\Q2qDpxDaily')
$own = $false
try { $own = $mx.WaitOne(0) } catch [System.Threading.AbandonedMutexException] { $own = $true }
if (-not $own) { exit 0 }
if (Test-Path -LiteralPath (Join-Path $dir 'disabled')) { Note 'kill switch present: nothing done'; exit 0 }
$child = RegV $pkPath 'DpxChild'; $trial = RegV $pkPath 'DpxTrial'
$kmd = FH (Join-Path $env:windir 'Q2qBaseline\20261122T211406283628Z\Q2qA660Pnp.sys')
$lv0 = "AltMode=$(RegV $liveKey 'AltMode') Ini=$(RegV $liveKey 'Ini') AltOff=$(RegV 'SYSTEM\CurrentControlSet\Enum\ACPI\Q2QC0B02\1\Device Parameters' 'Q2qAltOff')"
Note "start: DpxChild=[$child] DpxTrial=[$trial] kmd=$(if ($kmd.Length -ge 8) { $kmd.Substring(0, 8) } else { $kmd }) q2qbatt $lv0 pdlog=$(if ($pdOff) { 'off' } else { 'on' })"
PdLog
if ($child -ne 2) { PdOnly 'DpxChild is not 2: the KMD has no external child in this boot; nothing done' }
if ($null -ne $trial -and $trial -ne 0) { PdOnly 'DpxTrial is set: a DP trial thread owns the DP in this boot; nothing done' }
if ($KmdOk -notcontains $kmd) { PdOnly 'the installed KMD is not a known DpxIn reader (h4r6 / h4r6ab / h4r6it2 / h4r6cv / h4r6cv2 / h4r6cv2bo / h4r6e1 / h4r6e2 / h4r6e3 / h4r6e4 / h4r6e5 / h4r6e6 / h4r6e7 / h4r6e8 / h4r6e10 / h4r6e11 / h4r6e11tp2 / h4r6e11tp2cam): nothing done' }

# ---- the volatile DpxIn key. A DpxIn that is persistent (left by an old trial) is refused: DpxRails must never survive a boot ----
function DpxInSet($name, [int]$value) {
    try {
        $pk = $hk.OpenSubKey($pkPath, $true)
        $ik = $pk.CreateSubKey('DpxIn', [Microsoft.Win32.RegistryKeyPermissionCheck]::Default, [Microsoft.Win32.RegistryOptions]::Volatile)
        $persistent = $false
        try { $t = $ik.CreateSubKey('q2qvolprobe', [Microsoft.Win32.RegistryKeyPermissionCheck]::Default, [Microsoft.Win32.RegistryOptions]::None); $t.Close(); $ik.DeleteSubKey('q2qvolprobe', $false); $persistent = $true } catch { }
        if ($persistent) { $ik.Close(); $pk.Close(); Note "GUARD Parameters\DpxIn is a PERSISTENT key: $name not written (remove it offline)"; return $false }
        $ik.SetValue($name, $value, [Microsoft.Win32.RegistryValueKind]::DWord); $ik.Close(); $pk.Close()
        return $true
    } catch { Note ("DpxIn $name not written: " + $_.Exception.Message); return $false }
}

# ---- 1. rails (read only: qcspmi read IOCTL through q2ql1probe; no MMIO, no SPMI write) ----
function SpmiGate {
    $svc = Get-Service qcspmi -ErrorAction SilentlyContinue
    if (-not $svc -or $svc.Status -ne 'Running') { return 'qcspmi not running' }
    $img = RegV 'SYSTEM\CurrentControlSet\Services\qcspmi' 'ImagePath'
    $img = ($img -replace '^\\SystemRoot\\', "$env:SystemRoot\") -replace '^\\\?\?\\', ''
    if ($img -notmatch '^[A-Za-z]:') { $img = Join-Path $env:SystemRoot $img }
    if ((FH $img) -ne $AuditedSpmi) { return "qcspmi $img is not the audited binary" }
    return ''
}
function XhciPower {
    # DEVPKEY_Device_PowerData bytes 4-7 = most recent D-state (1 = D0, 4 = D3); '' when unknown
    try {
        $x = @(Get-PnpDevice -PresentOnly -ErrorAction Stop | Where-Object { $_.InstanceId -like 'ACPI\PNP0D10\*' })
        if (-not $x.Count) { return 'none' }
        $raw = @((Get-PnpDeviceProperty -InstanceId $x[0].InstanceId -KeyName 'DEVPKEY_Device_PowerData' -ErrorAction Stop).Data)
        if ($raw.Count -ge 8) { return 'D' + ([int]$raw[4] - 1) }
    } catch { }
    return ''
}
function Rails($ldo) {
    # LDO records of slave 1 (28 bytes: ppid, type, subtype, pad, 3 samples of 8): record 0 = L1 (ppid 0xC1), record 5 = L6 (0xC6);
    # sample 0 = ok, STATUS1 (bit 7 READY), VSET lo, hi, mode, EN_CTL (bit 7). L1 912-920 mV and L6 1200-1208 mV, both READY.
    if (-not $ldo -or $ldo.Length -lt 168) { return @{ Ok = $false; Text = 'no Ldo value' } }
    $r = foreach ($i in 0, 5) { $o = $i * 28; [pscustomobject]@{ Ppid = [int]$ldo[$o]; Ok = [int]$ldo[$o + 4]; Ready = ([int]$ldo[$o + 5] -shr 7); Mv = ([int]$ldo[$o + 6] -bor ([int]$ldo[$o + 7] -shl 8)); En = ([int]$ldo[$o + 9] -shr 7) } }
    $l1 = $r[0]; $l6 = $r[1]
    $ok = ($l1.Ppid -eq 0xC1 -and $l1.Ok -eq 1 -and $l1.Ready -eq 1 -and $l1.Mv -ge 912 -and $l1.Mv -le 920 -and $l6.Ppid -eq 0xC6 -and $l6.Ok -eq 1 -and $l6.Ready -eq 1 -and $l6.Mv -ge 1200 -and $l6.Mv -le 1208)
    return @{ Ok = $ok; Text = ('L1 ppid=0x{0:X2} ok={1} READY={2} EN={3} {4} mV | L6 ppid=0x{5:X2} ok={6} READY={7} EN={8} {9} mV' -f $l1.Ppid, $l1.Ok, $l1.Ready, $l1.En, $l1.Mv, $l6.Ppid, $l6.Ok, $l6.Ready, $l6.En, $l6.Mv) }
}
function ProbeOnce {
    $sys = Join-Path $dir 'q2ql1probe.sys'
    if ((FH $sys) -ne $ProbeSha) { return @{ Ok = $false; Text = 'probe hash mismatch'; Final = $true } }
    $old = RegV 'SYSTEM\CurrentControlSet\Services\Q2qL1Probe' 'ImagePath'
    if ($null -ne $old) {
        # a key left by an interrupted run of this script (same binary path) is removed; any other user of the name is left alone
        if ($old -notlike ('*' + $sys)) { return @{ Ok = $false; Text = "service Q2qL1Probe exists with another binary ($old)"; Final = $false } }
        $null = & sc.exe stop Q2qL1Probe 2>&1; $null = & sc.exe delete Q2qL1Probe 2>&1
        return @{ Ok = $false; Text = 'stale Q2qL1Probe service of this script removed; next try later'; Final = $false }
    }
    $c = (& sc.exe create Q2qL1Probe type= kernel start= demand error= ignore binPath= "$sys" 2>&1 | Out-String) -replace '\s+', ' '
    if ($LASTEXITCODE -ne 0) { return @{ Ok = $false; Text = "sc create: $c"; Final = $false } }
    $res = @{ Ok = $false; Text = 'no Dump key'; Final = $false }
    try {
        $null = & sc.exe start Q2qL1Probe 2>&1
        $k = $hk.OpenSubKey('SYSTEM\CurrentControlSet\Services\Q2qL1Probe\Dump')
        if ($k) {
            $os = [uint32]([BitConverter]::ToUInt32([BitConverter]::GetBytes([int]$k.GetValue('OpenStatus', 0)), 0))
            $res = Rails ([byte[]]$k.GetValue('Ldo')); $k.Close()
            $res.Text = ('open 0x{0:X8} ' -f $os) + $res.Text; $res.Final = $false
        }
    } finally {
        $null = & sc.exe stop Q2qL1Probe 2>&1
        $null = & sc.exe delete Q2qL1Probe 2>&1
    }
    return $res
}
$railsOk = $false
if ((RegV ($pkPath + '\DpxIn') 'DpxRails') -eq 1) { Note 'DpxRails is already 1 in this boot: rails step skipped'; $railsOk = $true }
$probes = 0; $lastWhy = ''
while (-not $railsOk -and (Up) -lt $RailsUntil -and $probes -lt 12) {
    $why = SpmiGate
    if (-not $why) { $xp = XhciPower; if ($xp -and $xp -ne 'D0') { $why = "xHCI $xp (L1 is voted in D0 only)" } }
    if ($why) { if ($why -ne $lastWhy) { Note "rails: waiting ($why)"; $lastWhy = $why }; PdWait 10; continue }
    $probes++
    $p = ProbeOnce
    Note "rails probe $probes ($(XhciPower)): $($p.Text)"
    if ($p.Ok) { if (DpxInSet 'DpxRails' 1) { $railsOk = $true; Note 'volatile DpxIn DpxRails=1 set: the KMD may read the QMP and run child 2' }; break }
    if ($p.Final) { break }
    $lastWhy = ''
    PdWait 20
}
if (-not $railsOk) { PdOnly "rails NOT proven (probes $probes, up $(Up)): DpxRails not set; the KMD stops child 2 before any QMP access; no external video in this boot" }

# ---- 2 + 3. DpxRot and the power request while the external monitor is up ----
function RotNow {
    # the CCD database (readable from session 0): the configuration set with the latest Timestamp, 00\00\Rotation 1..4
    $best = $null; $bt = [int64]-1
    try {
        foreach ($cs in (Get-ChildItem 'HKLM:\SYSTEM\CurrentControlSet\Control\GraphicsDrivers\Configuration' -ErrorAction Stop)) {
            $t = (Get-ItemProperty $cs.PSPath -ErrorAction SilentlyContinue).Timestamp
            if ($null -ne $t -and [int64]$t -gt $bt) { $bt = [int64]$t; $best = $cs }
        }
    } catch { }
    $rot = 0
    if ($best) { $r = (Get-ItemProperty (Join-Path $best.PSPath '00\00') -ErrorAction SilentlyContinue).Rotation; if ($r -ge 1 -and $r -le 4) { $rot = [int]$r - 1 } }
    return $rot
}
$script:awake = $null
function AwakeType {
    if ($script:awake) { return $true }
    try {
        Add-Type -ErrorAction Stop -TypeDefinition @'
using System; using System.Runtime.InteropServices;
public static class Q2qDpxAwake {
  [StructLayout(LayoutKind.Sequential, CharSet = CharSet.Unicode)] public struct RC { public uint Version; public uint Flags; [MarshalAs(UnmanagedType.LPWStr)] public string Simple; }
  [DllImport("kernel32.dll", SetLastError = true)] static extern IntPtr PowerCreateRequest(ref RC c);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool PowerSetRequest(IntPtr h, int t);
  [DllImport("kernel32.dll", SetLastError = true)] static extern bool PowerClearRequest(IntPtr h, int t);
  [DllImport("kernel32.dll")] public static extern uint SetThreadExecutionState(uint f);
  public static IntPtr H = IntPtr.Zero;
  public static string Hold() {
    if (H == IntPtr.Zero) {
      RC c = new RC(); c.Version = 0; c.Flags = 1; c.Simple = "q2q dpxdaily: external DP monitor connected";
      H = PowerCreateRequest(ref c);
      if (H == new IntPtr(-1)) { H = IntPtr.Zero; return "PowerCreateRequest failed " + Marshal.GetLastWin32Error(); }
    }
    return "display=" + PowerSetRequest(H, 0) + " system=" + PowerSetRequest(H, 1) + " execution=" + PowerSetRequest(H, 3) + " es=0x" + SetThreadExecutionState(0x80000003u).ToString("X");
  }
  public static string Release() {
    if (H == IntPtr.Zero) return "no request";
    return "display=" + PowerClearRequest(H, 0) + " system=" + PowerClearRequest(H, 1) + " execution=" + PowerClearRequest(H, 3) + " es=0x" + SetThreadExecutionState(0x80000000u).ToString("X");
  }
}
'@
        $script:awake = $true
    } catch { Note ('power request type failed: ' + $_.Exception.Message); $script:awake = $false }
    return $script:awake
}
$rotSent = $null; $nextRot = 0; $up = $false; $holding = $false; $refreshAt = 0
Note 'watching Q2qLive for the external monitor (AltState 8 + AltHpd 1)'
while ($true) {
    if (Test-Path -LiteralPath (Join-Path $dir 'disabled')) { if ($holding) { $null = [Q2qDpxAwake]::Release() }; Note 'kill switch written: stop'; exit 0 }
    $st = RegV $liveKey 'AltState'; $hpd = RegV $liveKey 'AltHpd'
    $now = ($st -eq 8 -and $hpd -eq 1)
    if ($now -ne $up) {
        $up = $now; $nextRot = 0
        $o = RegV ($pkPath + '\DpxOut') 'ExtConnects'
        if ($up) {
            $h = 'not available'
            if (AwakeType) { $h = [Q2qDpxAwake]::Hold(); $holding = $true; $refreshAt = (Up) + 30 }
            Note "external monitor UP (AltPin=$(RegV $liveKey 'AltPin') ExtConnects=$o): power request $h"
        } else {
            $h = if ($holding) { [Q2qDpxAwake]::Release() } else { 'none held' }
            $holding = $false
            Note "external monitor DOWN (AltState=$st AltHpd=$hpd ExtConnects=$o): power request released $h"
        }
    }
    if ($holding -and (Up) -ge $refreshAt) { $refreshAt = (Up) + 30; try { $null = [Q2qDpxAwake]::SetThreadExecutionState([uint32]2147483651) } catch { } }
    if ($up -and (Up) -ge $nextRot) {
        $nextRot = (Up) + 2
        $rn = RotNow
        if ($rn -ne $rotSent) { if (DpxInSet 'DpxRot' $rn) { Note "DpxRot $rotSent -> $rn"; $rotSent = $rn } }
    }
    if ($up) { ExtLog; PdWait 2 } else { PdWait 30 $true }   # ev4: + ExtLog   # ev1: monitor up = 2 s (DpxRot); else woken by any Q2qLive change, 30 s at most
}














# SIG # Begin signature block
# MIIHVwYJKoZIhvcNAQcCoIIHSDCCB0QCAQExDzANBglghkgBZQMEAgEFADB5Bgor
# BgEEAYI3AgEEoGswaTA0BgorBgEEAYI3AgEeMCYCAwEAAAQQH8w7YFlLCE63JNLG
# KX7zUQIBAAIBAAIBAAIBAAIBADAxMA0GCWCGSAFlAwQCAQUABCAcvc/R+DYl5ONl
# Vmgwgc5sauoFb3ygVNiFOZG+aE/tEaCCBDYwggQyMIICmqADAgECAhAXqm8TaXXe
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
# DQEJBDEiBCBlm6+5607n7CvRFBDohvwLA92gpcZyYqFxDxC8VYMg+jANBgkqhkiG
# 9w0BAQEFAASCAYB0iyYmqz2i0lIZ8dMcQcme6tL8o3lv4/iFhdhUxiQTBSu8f6I6
# sR6SIMDI8DFVFwkmKE1E4sh3IsvUmvjOW+BHLppigpYY25phWn9g9FOp/S55WypK
# amu7p8aYhf2Obk+CFCFixDY1B4oXXsN4DEi2xPs8tCmZe70EiLZ5znjq1F/OgzgK
# u9nhi9uaGG3q70oJFYvP8StadnpCRmach5vTBP8xkFhnimXi0u6oCEQYTs51a7Kx
# ++rklgi6teX6KIvPu+5hH6LDCCovYEy0TY+JqnVCao3qu2eUAxv9MJxYAaKkeIFJ
# Hp/LkHtKvQPoz3vAVvnRvcrco+FwutIbdE3YuiPrrt6/DuCq3CLQdgm/KNwAfogL
# yvgIgWpguv4V9moF9qDTBSupZTVR8nqnMwapNXogrRvg+y1EaE/uPBfTNzHLwfsG
# K+9PI3I5n+FDMBxgUzn1FXILI7ag+PflIEmXo7i/FhkFzZ+Rd0aHSLNH381W+KjC
# fwPhDh9QFaGTvRE=
# SIG # End signature block
