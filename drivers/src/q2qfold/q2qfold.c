/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfold (2026-11-27): Android-like display policy for the two panels of the Samsung Galaxy Z Fold3 (q2q) under Windows.
 *
 * The display miniport already reports the inner panel disconnected while the phone is folded and connected again when it
 * opens (hot-plug from the fold sensor). What Windows does not do on its own:
 *   1. open  -> only the inner panel shows the desktop. Windows remembers the last topology of the pair inner + cover
 *      (Extend the first time), and with two active monitors the shell hides the rotation lock (AR_MULTIMON).
 *   2. closed -> the cover panel follows the device orientation. Windows auto-rotates one integrated panel only.
 *
 * This program is one executable with two roles:
 *   q2qfold.exe            Win32 service "Q2qFold" (LocalSystem). It keeps one agent alive in the active console session
 *                          (SetDisplayConfig is refused outside the console session).
 *   q2qfold.exe --agent    the agent. Every change of the set of connected project panels (boot, fold, unfold, cover panel
 *                          arriving or leaving) applies the default once: with inner and cover both connected, "PC screen only"
 *                          (SDC_TOPOLOGY_INTERNAL = the inner panel). After that the user's choice in Settings > Display stays
 *                          until the next change of the set. While only the cover panel is connected (folded) it rotates the
 *                          cover panel from the accelerometer, unless rotation is locked (the same value the Windows rotation
 *                          lock writes: HKLM\SOFTWARE\Microsoft\Windows\CurrentVersion\AutoRotation\Enable = 0).
 *   q2qfold.exe --state    read-only: prints what the agent sees (run it in the console session).
 *
 * Panels are recognised by the EDID product ids the miniport gives them (monitor device path DISPLAY#QJQ0660# inner,
 * DISPLAY#QJQ0661# cover). When any other monitor is connected (USB-C video) the agent changes nothing.
 *
 * Frames. The accelerometer reaches Windows in the frame of the inner panel's native (landscape) mode: gW. The cover panel's
 * native mode is portrait with the hinge on its left; in that frame (x right, y up, z out of the cover glass):
 *     gC = ( gW.y, -gW.x, gW.z )                when the IMU sits in the half that carries the rear cameras (default), or
 *     gC = (-gW.y, -gW.x, -gW.z)                when it sits in the half that carries the cover panel (CoverFrame bit 0).
 * CoverFrame bit 1 turns the result by 180 degrees (a cover panel scanned upside down). Windows convention: gravity along -y is
 * the native orientation, along +x DMDO_90, along +y DMDO_180, along -x DMDO_270. 1.0.8: measured on the device (user test of
 * 2026-11-29: Windows itself showed the inner panel at DMDO_90, simple orientation 3, with gW.x = +0.88; 1.0.0-1.0.7 had the
 * x sign the other way round, so both cover landscapes came out 180 degrees off while portrait was right).
 *
 * Parameters (HKLM\SYSTEM\CurrentControlSet\Services\Q2qFold\Parameters, written by the INF, all REG_DWORD):
 *   Topology (1)  apply the default topology        Rotation (1)  rotate the cover panel while folded
 *   CoverFrame (0) see above                         Log (1)       journal to %ProgramData%\Q2qFold\q2qfold.log
 *   Tray (1)      rotation-lock icon in the notification area while folded
 *
 * Rotation lock while folded (1.0.2). Windows reports AR_NOSENSOR for the cover panel, so its own rotation-lock tile and switch
 * do not exist while the phone is closed. The lock itself is one value (AutoRotation\Enable) and this agent already obeys it,
 * so a lock set while open keeps holding when closed. To change it while closed the agent shows a notification-area icon only
 * in that posture: one tap toggles the same value, the icon and its tooltip show the state. Open, the icon goes away and the
 * Windows controls show the state the user left.
 *
 * Zero-path recovery (1.0.3, after fold4). Folded from "PC screen only", the miniport disconnects the inner panel and Windows
 * commits a configuration with no path at all; it does not light the cover by itself. Two faults kept 1.0.1 from lighting it:
 *   - with no active path GetDisplayConfigBufferSizes(QDC_ALL_PATHS) reports 0 mode elements (modes exist only for active
 *     paths) and QueryDisplayConfig rejects a zero element count with ERROR_INVALID_PARAMETER (87). Every query, including the
 *     one inside the explicit path call, failed before any SetDisplayConfig: query_all() now passes at least 1 for each count;
 *   - the miniport accepts a path only from source N to target N (q2q_disp_is_supported_vidpn), while QDC_ALL_PATHS also lists
 *     each panel behind the other source: the explicit call now takes the path whose source id equals its target id.
 * With no active path for ZERO_SETTLE_MS the agent lights the panel the policy wants (inner if connected, else cover): for the
 * cover its own path first, then SDC_TOPOLOGY_EXTERNAL (Windows classes the cover as external, so SDC_TOPOLOGY_INTERNAL fails
 * with 31 there); for the inner SDC_TOPOLOGY_INTERNAL first, then its own path. Every attempt is journaled.
 *
 * 1.0.4 (after fold5). In the empty state the size query reported 0 paths and 0 modes, and QueryDisplayConfig refused the 1/1
 * that 1.0.3 passed with ERROR_INSUFFICIENT_BUFFER (122), so the query still failed and 1.0.3's recovery (which needed it) never
 * ran. Now: the counts passed have a floor (32 paths, 64 modes, x4 on 122); a failing query is the empty state too when
 * QDC_ONLY_ACTIVE_PATHS counts no active path; the panels are taken from the list and from the present monitor devices; the
 * path of each panel from source N to target N is remembered from earlier queries and used when the list does not give it;
 * the GDI attach of that source is a third kind of attempt; and the path list is journaled once per episode.
 *
 * 1.0.5 (after fold6): once per unfold, after the default is in place, the inner panel's rotation is compared with the
 * database entry of the configuration; a difference is corrected only when the phone gives no orientation (flat or no
 * accelerometer) and rotation is not locked (inner_rotation_check).
 *
 * 1.2.0 (2026-12-03, H4d): an external monitor (USB-C DP alt mode, VidPN target 2 of the miniport h4) next to the panels.
 * Before, any other monitor made the agent change nothing, and Windows applied its own database: folded with the external
 * connected it committed cover + external extended ({1->1, 2->2}, pdl23), and the user found the external stuck. Now, with
 * Parameters\External (bit 0 folded, bit 1 open; default 3), every change of the connected set applies once, as the panel
 * default does (corrected for ENFORCE_MS, then the user's choice stays):
 *   folded + external (set 6): the external only (cover off; the external is the primary at its own preferred mode);
 *   open + external   (set 7): the inner panel and the external extended (cover off).
 * The paths are taken from QDC_ALL_PATHS, each from source N to target N (the miniport refuses other pairings, except its own
 * inner clone 0->2 next to 0->0), first as SDC_TOPOLOGY_SUPPLIED (the database's modes), then as SDC_USE_SUPPLIED_DISPLAY_CONFIG
 * with SDC_ALLOW_CHANGES (Windows picks modes and positions). External = 0 gives back the 1.1.1 behaviour.
 *
 * 1.2.1 (2026-12-04, user request): Parameters\External bit 2 (4) = folded keeps the cover on; new default External = 7.
 *   folded + external (set 6) with bit 2: the cover (QJQ0661) and the external extended, each at its own preferred mode, the
 *   external first and made the primary (its source moved to (0,0), the others shifted by the same offset, saved to the
 *   database), so Windows' own database entry (pdl23: external stuck at the inner panel's mode) is not what stays.
 *   Same per-path method (source N -> target N, SDC_TOPOLOGY_SUPPLIED, then SDC_USE_SUPPLIED_DISPLAY_CONFIG|SDC_ALLOW_CHANGES),
 *   once per change of the connected set (then the user's choice stays). With bit 2 clear: 1.2.0 (external only).
 *
 * 1.2.2 (2026-12-04, user request): folded + external with the case closed over the cover panel = the external only. The
 *   miniport already blanks the cover when the cover-case hall (TLMM gpio26) reads closed (panel reason 4), but the cover stays
 *   in the desktop topology. The agent now reads the hall from q2qbatt 0.3.15 (volatile Enum\ACPI\Q2QC0B02\1\Device
 *   Parameters\Q2qLive, CaseClosed 0 open / 1 closed; absent or another value = open, i.e. 1.2.1 behaviour), debounced
 *   CASE_DEBOUNCE_MS (a flap shorter than that changes nothing). In set 6 with External bits 0 and 2: case closed -> the
 *   policy is "external only" (cover out of the topology); case open again -> "cover + external" (external primary), each
 *   applied once per debounced change, as a set change is. DECISION: without an external monitor (set 2) the cover is NEVER
 *   removed (Windows would have no display); there the miniport's panel-off stays the only effect, as before.
 *
 * 1.2.3 (2026-12-04 night, battery): folded idle cost (fd1: WUDFHost/qcsensors.dll 25 % of a core, 13.352 interrupts/s against
 *   2.530/s unfolded, pw2: -298 mA against -86 mA) comes with the agent's accelerometer client, opened only while folded for the
 *   cover rotation and read by polling (GetData every TICK_MS) without any report interval, so the sensor runs at the driver's
 *   default rate. After opening a sensor (accelerometer, light sensor) the agent now logs its minimum and current report
 *   interval and asks for Parameters\AccIntervalMs (default 200 ms = TICK_MS, never below the sensor's minimum) through
 *   SENSOR_PROPERTY_CURRENT_REPORT_INTERVAL. AccIntervalMs = 0: nothing set (1.2.2 behaviour). Everything else is 1.2.2.
 *   (fd2: the interval is applied, 20 -> 200 ms, but the folded cost stays: the daily keeps AccIntervalMs = 0.)
 *
 * 1.2.4 (2026-12-04 night, battery): fd3 isolated the folded cost: with the agent's cover rotation off (Rotation 0, no
 *   accelerometer client) WUDFHost goes 23 % -> 0.4-0.9 %, SensrSvc 12 % -> 0, interrupts 11.300-13.400/s -> 3.400/s (= unfolded);
 *   the rotation lock (AutoRotation Enable 0) changes nothing, and the report interval (fd2) neither: the cost is each GetData poll
 *   (one every TICK_MS = 5 a second, ~50 ms of driver CPU each). Folded, the agent now reads the accelerometer every
 *   Parameters\AccPollMs (default 1000 ms) while the cover orientation is the wanted one, and every tick only while a different
 *   orientation is being confirmed (the 3 matching samples as before): a turn is seen within ~1 s and applied ~0.4 s later.
 *   AccPollMs = 0: every tick (1.2.3 behaviour).
 *
 * 1.3.0 (2026-12-06, cover front: faster switch to the cover, Windows' own brightness slider and rotation lock while folded).
 *   The miniport (KMD h4r6cv) publishes its fold decision in the volatile key Services\Q2qA660Pnp\Live (Folded, FoldSeq, FoldMs =
 *   interrupt time in ms of the decision, CoverCommitMs, CoverFlipMs). The agent waits on that key (RegNotifyChangeKeyValue) and,
 *   with Parameters\FoldEarly (default 1):
 *   - folded while the inner panel is still connected (before the miniport's make-before-break disconnect, or for good with the
 *     miniport's Parameters\Q2qFoldKeep = 1): makes the cover the only active path at once (source 1 -> target 1, supplied config,
 *     NOT saved to the database, so the pair's stored "inner only" stays what Windows applies on an unfold with a hot-plug). Before,
 *     the inner panel stayed in the topology until the miniport's 4 s fallback, then Windows committed an empty topology and the
 *     agent's zero-path recovery lit the cover (fd1: 6.3 s from the simulated fold to the cover path);
 *   - while folded with the inner panel connected and inactive, it behaves as in set 2 (cover rotation, cover brightness, tray);
 *   - unfolded again with both panels still connected (Q2qFoldKeep), the default (inner only) is applied at once, as on a set change.
 *   Journal: "KMD fold" lines with the miniport's decision time, the agent's delay and the cover commit / first flip once known;
 *   the folded sample line also carries GetAutoRotationState. Without the key (another miniport) nothing changes (1.2.4).
 *
 * 1.3.1 (2026-12-06, after cv1-cv3): (a) while the miniport says folded, the inner panel counts as absent for the whole policy
 *   (it may stay connected with Q2qFoldKeep = 1): folded + a USB-C monitor is set 6 again (the 1.2.x external policy, never the
 *   open one with the dark inner panel), and a set change caused by the miniport's fold state skips the settle wait;
 *   (b) folded, q2qfold owns the cover brightness (Q2qCoverBr bit 9, KMD h4r6cv2): Windows' levels then reach only the inner
 *   panel, so adaptive brightness from the inner-side sensor (0-4 lux folded) no longer dims the cover; the cover follows the
 *   user's level (the slider writes it to the power setting) within ~250 ms.
 *
 * 1.4.0 (2026-12-06, cover ambient light): qcSensors v6 (drivers/tools/make_qcsensors_q2q.py) exposes the SLPI's second ambient light
 *   sensor, the STK3A9X under the cover panel (SUID 6a96..1071; device interface reference string {4795ECEA-145F-6A96-xxxx-
 *   2EAC2A9A1071}), as a second Windows light sensor; Windows' own adaptive brightness keeps the default one (TCS3407, inner side)
 *   for the inner panel. Folded, with "change brightness automatically" on (the power setting Windows' switch writes, AC or DC),
 *   the agent reads THAT sensor (picked by the device path, never the default) once every Parameters\CoverAlsPollMs (default
 *   1000), smooths the lux in log10(lux + 1) (time constant 1.5 s brightening, 4 s dimming) and sets the cover level from the
 *   light response curve qcSensors publishes for both light sensors (SENSOR_PROPERTY_LIGHT_RESPONSE_CURVE, al1: 11 % at 0 lux,
 *   66 % at 100 lux, 100 % at 500 lux, linear in between: the curve Windows' adaptive brightness uses on the inner panel)
 *   shifted by the user's slider level ((user - 50) / 2), clamped 5..100. A sensor-driven change
 *   is written when it is 2 or more levels, or any difference after 4 s; a change of the user's level or of the switch at once.
 *   Automatic off (or no cover sensor): the user's level, as 1.3.1. Parameters\CoverAls = 0 turns the sensor off;
 *   Parameters\CoverLuxSim (test only, absent by default) = lux + 1 replaces the sensor reading (the trials inject light this way).
 *   Journal: "cover als" lines (raw and smoothed lux, level) at most every 5 s while folded, plus every level write.
 *   Default light sensor: with two light sensors Windows (LightSensor.GetDefault, al1) took the cover one, so Windows' adaptive
 *   brightness of the inner panel would have followed the cover side. The agent keeps DEVPKEY_Sensor_IsPrimary of the light sensor
 *   interfaces as TRUE for the inner-side sensor and FALSE for the cover one (checked every 10 s, set only on a difference;
 *   Parameters\CoverAlsPrimary = 0 turns it off).
 *
 * 1.5.0 (2026-12-06, services efficiency): folded, the cover rotation's accelerometer is read by events instead of GetData polling.
 *   ef3: the whole folded idle cost (~12-14 % of a core in WUDFHost + the sensor service) is the GetData of the accelerometer every
 *   AccPollMs (1 s); without the accelerometer client it disappears. With Parameters\AccEvents (default 1) the agent registers an
 *   ISensorEvents sink on the accelerometer (OnDataUpdated), asks Parameters\AccEvtMs as the report interval (default 500, never
 *   below the sensor's minimum) and, with Parameters\AccEvtSensMg (milli-g, default 0 = not set), a change sensitivity on X/Y/Z; the
 *   tick uses the newest sample it has not used yet (the same 3-sample confirmation as before, so a turn is applied after 3 samples).
 *   AccEvents = 0: GetData polling (1.4.0). The journal counts the samples received per folded period.
 *
 * 1.5.1 (2026-12-15, cover auto-rotation): every folded cover rotation since 2026-12-07 failed with DISP_CHANGE_FAILED (-1)
 *   (q2qfold.log, backups/user-session-20261215d), the last success being 2026-11-27 (fold6: cover-alone set, saved to the
 *   database). Since 2026-12-06 the miniport keeps the inner child connected while folded (Q2qFoldKeep = 1) and 1.3.0 makes the
 *   cover the only active path with a supplied configuration NOT saved to the database; ChangeDisplaySettingsEx with
 *   CDS_UPDATEREGISTRY then fails. Now, when it fails: the same change without the registry update (flags 0, dynamic), and if that
 *   fails too, the CCD route (QueryDisplayConfig of the active paths, the cover path's target rotation set and its source mode
 *   turned, SetDisplayConfig SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES, not saved). The journal line gives the
 *   three results. Test only: Parameters\CoverRotSim = orientation + 1 (1..4) replaces the accelerometer and the lock while folded
 *   (absent by default; read once a second; it also acts with the console display off, so a trial without a person can run it).
 *
 * 1.5.2 (2026-12-15, user test): with a USB-C monitor connected the folded phone is set 6 (cover + external) and the folded
 *   behaviour (cover rotation, cover brightness, lock icon) ran only in set 2: is_folded_set() takes both (q2qfold.log of
 *   backups/user-session-20261215e: 73 s folded in set 6 without one 'folded sample' line, rotation at once in set 2).
 *
 * 1.5.3 (2026-12-15, user test): folded + external + the case closed over the cover sometimes left a second display (the inner
 *   panel) active. q2qfold.log + KMD journal of backups/user-session-20261215f: case closed -> "external only" applied (set 6), then
 *   the miniport reports the cover disconnected (case closed) -> set 4, which had no policy; Windows then recalled its own topology
 *   for the connected pair {inner, external} (the inner monitor stays connected while folded): a CLONE of source 0 (2208x1768) on
 *   the inner and the external (KMD commit of source 0 with two paths). The policy now follows the fold sensor (the miniport's
 *   published fold state), not which panels are present: folded (KMD fold 1) + an external = set 4 handled as set 6 with the case
 *   closed (external only); open with the cover absent (set 5) = as set 7 (inner + external). While folded with an external, an
 *   inner path that comes back later (Windows' recall after the enforcement window) re-arms the policy (at most every 10 s).
 *   Pure mapping ext_policy_fold(); host self-tested.
 *
 * 1.5.4 (2026-12-15, diagnosis): the external monitor's mode change in Settings never reaches the miniport's CommitVidPn (the
 *   modes are validated and pinned while Windows builds the list, nothing follows the user's choice). Parameters ExtModeProbe
 *   (default 1; 0 = off): once per external connection, 5 s after its topology is in place, the agent lists the monitor's GDI
 *   modes and tries a mode change to another rate of the same size (else another size) and back, through every route, logging
 *   each return code and the miniport's Live counters (IsSupported 2->2, cofunctional pins, source-2 commits) before and after:
 *   CDS_TEST, CCD SDC_VALIDATE, CCD SDC_APPLY (not saved), ChangeDisplaySettingsEx dynamic, ChangeDisplaySettingsEx
 *   CDS_UPDATEREGISTRY. The monitor changes mode for a few seconds and goes back to the mode it had.
 *
 * 1.5.5 (2026-12-15, diagnosis): the 1.5.4 probe showed ChangeDisplaySettingsEx (dynamic and registry) changing the monitor's
 *   mode through the miniport, and SetDisplayConfig with SDC_USE_SUPPLIED_DISPLAY_CONFIG failing with 31 before any miniport
 *   call. Suspect: the paths' scaling Windows returns (aspect-ratio-centred-max from its database) against the identity-only
 *   scaling the miniport declared. Two validate-only re-applies of the active configuration are logged: as queried, and with
 *   every path's scaling set to identity (plus each path's source/target, scaling, rotation and refresh): once ~10 s after the
 *   agent starts (the panels) and at the start of each monitor probe. Nothing is applied by them.
 *
 * 1.5.6 (2026-12-16, diagnosis, also on the sign-in screen): Parameters ExtModeProbe = 2 adds, ~12 s after the agent starts,
 *   rate changes of the inner panel (target 0, which offers 120 and 60 Hz) through CCD in five forms, each followed by the
 *   rate QueryDisplayConfig then reports and a return to 120 Hz (as queried before): 1 the target mode's timing set to 60 Hz with
 *   Settings' flags (APPLY | USE_SUPPLIED | SAVE_TO_DATABASE | ALLOW_CHANGES); 2 the same without ALLOW_CHANGES; 3 the target mode
 *   left to Windows (index invalid) with refreshRate 60; 4 as 1 with vSyncFreqDivider 1; 5 as 1 with the 60 Hz mode's
 *   videoStandard field 0. The log lines start with "ratetest".
 */
#pragma warning(disable: 4201 4214 4005)
#define COBJMACROS
#include <windows.h>
#include <initguid.h>
#include <propkeydef.h>
#include <sensorsapi.h>
#include <sensors.h>
#include <propvarutil.h>
#include <strsafe.h>
#include <portabledevicetypes.h>
#pragma comment(lib, "PortableDeviceGuids.lib") /* 1.2.3: IPortableDeviceValues for the report interval */
#include <stdio.h>
#include <stdlib.h>
#include <math.h>
#include <wctype.h>
#include <shellapi.h>
#include <cfgmgr32.h>
#pragma comment(lib, "cfgmgr32.lib") /* 1.0.4: monitor presence */
#include <powrprof.h>
#pragma comment(lib, "powrprof.lib") /* 1.1.0: user brightness and the adaptive-brightness switch */

DEFINE_GUID(Q2Q_CONSOLE_DISPLAY_STATE, 0x6fe69556, 0x704a, 0x47a0, 0x8f, 0x24, 0xc2, 0x8d, 0x93, 0x6f, 0xda, 0x47);
DEFINE_GUID(Q2Q_MONITOR_INTERFACE, 0xe6f07b5f, 0xee97, 0x4a90, 0xb0, 0x76, 0x33, 0xf5, 0x7b, 0xf4, 0xea, 0xa7); /* GUID_DEVINTERFACE_MONITOR */

#define SVC_NAME L"Q2qFold"
#define PARAM_KEY L"SYSTEM\\CurrentControlSet\\Services\\Q2qFold\\Parameters"
#define STATE_KEY L"SYSTEM\\CurrentControlSet\\Services\\Q2qFold\\State"
#define AUTOROT_KEY L"SOFTWARE\\Microsoft\\Windows\\CurrentVersion\\AutoRotation"
#define TICK_MS 200
#define SETTLE_MS 700        /* quiet time after the last display change before the default is applied */
#define ENFORCE_MS 6000      /* window after a set change in which Windows' own late re-configuration is corrected */
#define ZERO_SETTLE_MS 500   /* 1.0.3: no active path for this long -> the agent lights a panel (Windows commits within ~0.2 s) */
#define ZERO_GAP_MS 400      /* 1.0.3: between two recovery attempts */
#define ZERO_TRIES 8         /* 1.0.3: recovery attempts per episode */

static DWORD p_topology = 1, p_rotation = 1, p_frame = 0, p_log = 1, p_tray = 1, p_covbr = 1, p_external = 7; /* 1.2.0: External; 1.2.1: default 7 */
static DWORD p_accint = 200; /* 1.2.3: sensor report interval in ms asked after opening a sensor; 0 = not set (1.2.2) */
static DWORD p_accpoll = 1000; /* 1.2.4: folded accelerometer poll period while the orientation is stable; 0 = every tick (1.2.3) */
static ULONGLONG accNextRead; /* 1.2.4 */
static DWORD p_accevt = 1, p_accevtms = 500, p_accevtsens = 0; /* 1.5.0: accelerometer by events, report interval, change sensitivity (mg) */
static DWORD p_foldearly = 1; /* 1.3.0: act on the miniport's published fold state */
static DWORD p_probe; /* 1.5.4: ExtModeProbe (set by read_params, default 1) */
static DWORD p_coveral = 1, p_alspoll = 1000, p_alsprimary = 1; /* 1.4.0: cover light sensor while folded, its poll period, primary fix */
static const char *role = "svc";

/* ---- journal ---- */
static void logf_(const char *fmt, ...)
{
    WCHAR dir[MAX_PATH], path[MAX_PATH], old[MAX_PATH];
    char line[600], text[500];
    SYSTEMTIME st;
    DWORD written, n;
    HANDLE f;
    LARGE_INTEGER size;
    va_list ap;
    if (!p_log) return;
    n = GetEnvironmentVariableW(L"ProgramData", dir, ARRAYSIZE(dir));
    if (!n || n >= ARRAYSIZE(dir)) return;
    if (FAILED(StringCchCatW(dir, ARRAYSIZE(dir), L"\\Q2qFold"))) return;
    CreateDirectoryW(dir, NULL);
    if (FAILED(StringCchPrintfW(path, ARRAYSIZE(path), L"%s\\q2qfold.log", dir))) return;
    f = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (f == INVALID_HANDLE_VALUE) return;
    if (GetFileSizeEx(f, &size) && size.QuadPart > 512 * 1024) { /* keep one previous file */
        CloseHandle(f);
        if (SUCCEEDED(StringCchPrintfW(old, ARRAYSIZE(old), L"%s\\q2qfold.old.log", dir))) MoveFileExW(path, old, MOVEFILE_REPLACE_EXISTING);
        f = CreateFileW(path, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
        if (f == INVALID_HANDLE_VALUE) return;
    }
    va_start(ap, fmt);
    (void)StringCchVPrintfA(text, ARRAYSIZE(text), fmt, ap);
    va_end(ap);
    GetLocalTime(&st);
    if (SUCCEEDED(StringCchPrintfA(line, ARRAYSIZE(line), "%04u-%02u-%02uT%02u:%02u:%02u.%03u up %llu.%03llu %s %s\r\n", st.wYear, st.wMonth, st.wDay,
            st.wHour, st.wMinute, st.wSecond, st.wMilliseconds, GetTickCount64() / 1000, GetTickCount64() % 1000, role, text)))
        WriteFile(f, line, (DWORD)strlen(line), &written, NULL);
    CloseHandle(f);
}

static DWORD reg_dword(HKEY root, const WCHAR *key, const WCHAR *name, DWORD fallback)
{
    DWORD v = 0, size = sizeof(v), type = 0;
    if (RegGetValueW(root, key, name, RRF_RT_REG_DWORD, &type, &v, &size) != ERROR_SUCCESS) return fallback;
    return v;
}

static void read_params(void)
{
    p_log = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"Log", 1);
    p_tray = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"Tray", 1);
    p_topology = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"Topology", 1);
    p_rotation = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"Rotation", 1);
    p_frame = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"CoverFrame", 0);
    p_covbr = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"CoverBrightness", 1); /* 1.1.0 */
    p_external = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"External", 7); /* 1.2.0; 1.2.1: default 7 */
    p_accint = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"AccIntervalMs", 200); /* 1.2.3 */
    p_accpoll = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"AccPollMs", 1000); /* 1.2.4 */
    p_accevt = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"AccEvents", 1); /* 1.5.0 */
    p_accevtms = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"AccEvtMs", 500); /* 1.5.0 */
    if (p_accevtms < 20) p_accevtms = 20;
    p_accevtsens = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"AccEvtSensMg", 0); /* 1.5.0 */
    p_foldearly = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"FoldEarly", 1); /* 1.3.0 */
    p_coveral = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"CoverAls", 1); /* 1.4.0 */
    p_alspoll = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"CoverAlsPollMs", 1000); /* 1.4.0 */
    if (p_alspoll < 200) p_alspoll = 200;
    p_alsprimary = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"CoverAlsPrimary", 1); /* 1.4.0 */
    p_probe = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"ExtModeProbe", 1); /* 1.5.4 */
}

/* 1.3.0: the miniport's published fold state (KMD h4r6cv). Interrupt time in ms, the clock of the miniport's FoldMs / CoverCommitMs /
 * CoverFlipMs (QueryInterruptTime, Windows 10+; GetTickCount64 as the fallback). */
#define KMD_LIVE_KEY L"SYSTEM\\CurrentControlSet\\Services\\Q2qA660Pnp\\Live"
typedef struct { int folded; DWORD seq, foldMs, commitMs, flipMs; } KMDLIVE;
static ULONGLONG it_ms(void)
{
    static VOID (WINAPI *qit)(PULONGLONG);
    static int looked;
    ULONGLONG t = 0;
    if (!looked) { HMODULE m = GetModuleHandleW(L"kernelbase.dll"); looked = 1; if (m) qit = (VOID (WINAPI *)(PULONGLONG))(void *)GetProcAddress(m, "QueryInterruptTime"); }
    if (qit) { qit(&t); return t / 10000ULL; }
    return GetTickCount64();
}
static void kmd_live(KMDLIVE *k)
{
    k->folded = (int)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"Folded", (DWORD)-1);
    k->seq = reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"FoldSeq", 0);
    k->foldMs = reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"FoldMs", 0);
    k->commitMs = reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"CoverCommitMs", 0);
    k->flipMs = reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"CoverFlipMs", 0);
    if (k->folded != 0 && k->folded != 1) k->folded = -1;
}

/* ---- displays ---- */
typedef struct { BOOL present, active; WCHAR gdi[CCHDEVICENAME]; } MON;
typedef struct { MON inner, cover; int others, othersActive, active; LONG error; int call; UINT32 paths, sizeP, sizeM, passP, passM; } DISPLAYS; /* 1.2.0: othersActive */

/* 1.0.3/1.0.4: every display query goes through here.
 * fold4 (1.0.1): with no active path the size query reported 0 modes and QueryDisplayConfig refused the zero count (87).
 * fold5 (1.0.3): in the same state the size query reported 0 paths AND 0 modes, and QueryDisplayConfig refused the 1/1 that
 * 1.0.3 passed with ERROR_INSUFFICIENT_BUFFER (122): it has more to return than the size query says. So the counts passed are
 * never below a floor, and the floor grows 4x on 122 (the size query need not grow with it). call: 1 the size query failed,
 * 2 QueryDisplayConfig failed, 0 allocation; sizeP/sizeM what the size query reported, passP/passM the counts last passed. */
#define Q2Q_QDC_FLOOR_PATHS 32
#define Q2Q_QDC_FLOOR_MODES 64
typedef struct { DISPLAYCONFIG_PATH_INFO *paths; DISPLAYCONFIG_MODE_INFO *modes; UINT32 np, nm, sizeP, sizeM, passP, passM; int call; } ALLPATHS;

static void query_free(ALLPATHS *q) { free(q->paths); free(q->modes); q->paths = NULL; q->modes = NULL; }

static LONG query_paths(UINT32 flags, ALLPATHS *q)
{
    LONG rc = ERROR_SUCCESS;
    UINT32 floorP = Q2Q_QDC_FLOOR_PATHS, floorM = Q2Q_QDC_FLOOR_MODES;
    int tries;
    ZeroMemory(q, sizeof(*q));
    for (tries = 0; tries < 4; ++tries) { /* floors 32/64, 128/256, 512/1024, 2048/4096 */
        UINT32 np = 0, nm = 0;
        rc = GetDisplayConfigBufferSizes(flags, &np, &nm);
        if (rc != ERROR_SUCCESS) { q->call = 1; return rc; }
        q->sizeP = np; q->sizeM = nm;
        if (np < floorP) np = floorP;
        if (nm < floorM) nm = floorM;
        q->passP = np; q->passM = nm;
        q->paths = (DISPLAYCONFIG_PATH_INFO *)calloc(np, sizeof(*q->paths));
        q->modes = (DISPLAYCONFIG_MODE_INFO *)calloc(nm, sizeof(*q->modes));
        if (!q->paths || !q->modes) { query_free(q); q->call = 0; return ERROR_OUTOFMEMORY; }
        rc = QueryDisplayConfig(flags, &np, q->paths, &nm, q->modes, NULL);
        if (rc == ERROR_SUCCESS) { q->np = np; q->nm = nm; return rc; }
        query_free(q);
        if (rc != ERROR_INSUFFICIENT_BUFFER) break;
        floorP = q->passP * 4; floorM = q->passM * 4;
    }
    q->call = 2;
    return rc;
}

static LONG query_all(ALLPATHS *q) { return query_paths(QDC_ALL_PATHS, q); }

static const char *query_call_name(int call)
{
    return call == 1 ? "GetDisplayConfigBufferSizes" : call == 2 ? "QueryDisplayConfig" : "allocation";
}

/* 1.0.4: active paths by QDC_ONLY_ACTIVE_PATHS (the fold4/fold5 observer read 0 this way while QDC_ALL_PATHS failed); -1 when
 * this query fails too. */
static int active_count(LONG *rc)
{
    ALLPATHS q;
    UINT32 i;
    int n = 0;
    *rc = query_paths(QDC_ONLY_ACTIVE_PATHS, &q);
    if (*rc != ERROR_SUCCESS) return -1;
    for (i = 0; i < q.np; ++i) if (q.paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE) ++n;
    query_free(&q);
    return n;
}

/* 1.0.4: which project monitors exist for Plug and Play (present monitor interfaces), independent of the display configuration
 * database. The miniport's disconnect removes the monitor device (fold4: the inner path's target lost its QJQ0660 name). */
static CONFIGRET monitors_present(BOOL *inner, BOOL *cover)
{
    GUID g = Q2Q_MONITOR_INTERFACE;
    ULONG len = 0;
    WCHAR *list, *p;
    CONFIGRET cr;
    *inner = *cover = FALSE;
    cr = CM_Get_Device_Interface_List_SizeW(&len, &g, NULL, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    if (cr != CR_SUCCESS || len < 2) return cr;
    list = (WCHAR *)calloc(len, sizeof(WCHAR));
    if (!list) return CR_OUT_OF_MEMORY;
    cr = CM_Get_Device_Interface_ListW(&g, NULL, list, len, CM_GET_DEVICE_INTERFACE_LIST_PRESENT);
    if (cr == CR_SUCCESS)
        for (p = list; p < list + len && *p; p += wcslen(p) + 1) {
            CharUpperBuffW(p, (DWORD)wcslen(p));
            if (wcsstr(p, L"#QJQ0660#")) *inner = TRUE;
            else if (wcsstr(p, L"#QJQ0661#")) *cover = TRUE;
        }
    free(list);
    return cr;
}

/* 1.0.4: the last path seen for each panel from source N to target N (0 inner, 1 cover) and the GDI name of its source, kept
 * from every successful query, so the panel can still be lit when the empty state hides it from QDC_ALL_PATHS. */
typedef struct { BOOL valid; DISPLAYCONFIG_PATH_INFO path; WCHAR gdi[CCHDEVICENAME]; } KNOWN;
static KNOWN known[2];

static BOOL same_path(const DISPLAYCONFIG_PATH_INFO *a, const DISPLAYCONFIG_PATH_INFO *b)
{
    return a->sourceInfo.adapterId.LowPart == b->sourceInfo.adapterId.LowPart && a->sourceInfo.adapterId.HighPart == b->sourceInfo.adapterId.HighPart &&
        a->targetInfo.adapterId.LowPart == b->targetInfo.adapterId.LowPart && a->targetInfo.adapterId.HighPart == b->targetInfo.adapterId.HighPart &&
        a->sourceInfo.id == b->sourceInfo.id && a->targetInfo.id == b->targetInfo.id;
}

static void known_note(int panel, const DISPLAYCONFIG_PATH_INFO *p)
{
    KNOWN *k = &known[panel];
    DISPLAYCONFIG_SOURCE_DEVICE_NAME sn;
    if (k->valid && same_path(&k->path, p)) return;
    k->path = *p;
    k->valid = TRUE;
    k->gdi[0] = 0;
    ZeroMemory(&sn, sizeof(sn));
    sn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
    sn.header.size = sizeof(sn);
    sn.header.adapterId = p->sourceInfo.adapterId;
    sn.header.id = p->sourceInfo.id;
    if (DisplayConfigGetDeviceInfo(&sn.header) == ERROR_SUCCESS) (void)StringCchCopyW(k->gdi, ARRAYSIZE(k->gdi), sn.viewGdiDeviceName);
    logf_("%s path known: source %u -> target %u, adapter %08lx:%08lx, GDI %ls", panel ? "cover" : "inner", p->sourceInfo.id, p->targetInfo.id,
        (unsigned long)p->sourceInfo.adapterId.HighPart, (unsigned long)p->sourceInfo.adapterId.LowPart, k->gdi[0] ? k->gdi : L"?");
}

static void query_displays(DISPLAYS *d)
{
    ALLPATHS q;
    UINT32 i;
    LONG rc;
    WCHAR seen[16][160];
    int nseen = 0, k;
    ZeroMemory(d, sizeof(*d));
    rc = query_all(&q);
    d->call = q.call; d->sizeP = q.sizeP; d->sizeM = q.sizeM; d->passP = q.passP; d->passM = q.passM;
    if (rc != ERROR_SUCCESS) { d->error = rc; return; }
    d->paths = q.np;
    for (i = 0; i < q.np; ++i) {
        const DISPLAYCONFIG_PATH_INFO *paths = q.paths;
        DISPLAYCONFIG_TARGET_DEVICE_NAME tn;
        MON *m = NULL;
        BOOL act = (paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE) != 0;
        if (act) ++d->active; /* 1.0.3: counted before any filter; 0 = nothing lit at all */
        if (!paths[i].targetInfo.targetAvailable && !act) continue;
        ZeroMemory(&tn, sizeof(tn));
        tn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        tn.header.size = sizeof(tn);
        tn.header.adapterId = paths[i].targetInfo.adapterId;
        tn.header.id = paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&tn.header) != ERROR_SUCCESS) continue;
        CharUpperBuffW(tn.monitorDevicePath, (DWORD)wcsnlen(tn.monitorDevicePath, ARRAYSIZE(tn.monitorDevicePath)));
        if (wcsstr(tn.monitorDevicePath, L"#QJQ0660#")) m = &d->inner;
        else if (wcsstr(tn.monitorDevicePath, L"#QJQ0661#")) m = &d->cover;
        if (!m) { /* another monitor: count each target once */
            if (act) ++d->othersActive; /* 1.2.0: active paths to another monitor */
            for (k = 0; k < nseen; ++k) if (!wcsncmp(seen[k], tn.monitorDevicePath, 159)) break;
            if (k == nseen && nseen < 16) { (void)StringCchCopyNW(seen[nseen], 160, tn.monitorDevicePath, 159); ++nseen; ++d->others; }
            continue;
        }
        m->present = TRUE;
        if (paths[i].sourceInfo.id == paths[i].targetInfo.id) known_note(m == &d->inner ? 0 : 1, &paths[i]); /* 1.0.4 */
        if (act) {
            DISPLAYCONFIG_SOURCE_DEVICE_NAME sn;
            m->active = TRUE;
            ZeroMemory(&sn, sizeof(sn));
            sn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME;
            sn.header.size = sizeof(sn);
            sn.header.adapterId = paths[i].sourceInfo.adapterId;
            sn.header.id = paths[i].sourceInfo.id;
            if (DisplayConfigGetDeviceInfo(&sn.header) == ERROR_SUCCESS) (void)StringCchCopyW(m->gdi, ARRAYSIZE(m->gdi), sn.viewGdiDeviceName);
        }
    }
    query_free(&q);
}

/* Display changes run on a thread attached to the input desktop, so they also work on the lock and sign-in screens. */
typedef struct { int op; WCHAR gdi[CCHDEVICENAME]; DWORD orientation; LONG result; HDESK desk; LONG first, dyn, ccd; } CALL; /* 1.5.1: first, dyn, ccd */

/* 1.5.1: the cover's rotation through CCD (active paths only, nothing saved): target rotation of the path whose source is `gdi`,
 * its source mode turned when the orientation changes between portrait and landscape. 0 = done; else 2000 + query error,
 * 2100 = no such path, 3000 + SetDisplayConfig error. */
static LONG rotate_ccd(const WCHAR *gdi, DWORD orientation)
{
    UINT32 np = 0, nm = 0, i, idx;
    DISPLAYCONFIG_PATH_INFO *p = NULL;
    DISPLAYCONFIG_MODE_INFO *m = NULL;
    LONG rc;
    static const DISPLAYCONFIG_ROTATION rot[4] = { DISPLAYCONFIG_ROTATION_IDENTITY, DISPLAYCONFIG_ROTATION_ROTATE90, DISPLAYCONFIG_ROTATION_ROTATE180, DISPLAYCONFIG_ROTATION_ROTATE270 };
    if (orientation > 3) return 2100;
    rc = GetDisplayConfigBufferSizes(QDC_ONLY_ACTIVE_PATHS, &np, &nm);
    if (rc != ERROR_SUCCESS) return 2000 + rc;
    np += 2; nm += 4;
    p = (DISPLAYCONFIG_PATH_INFO *)calloc(np, sizeof(*p)); m = (DISPLAYCONFIG_MODE_INFO *)calloc(nm, sizeof(*m));
    if (!p || !m) { free(p); free(m); return 2000 + ERROR_OUTOFMEMORY; }
    rc = QueryDisplayConfig(QDC_ONLY_ACTIVE_PATHS, &np, p, &nm, m, NULL);
    if (rc != ERROR_SUCCESS) { free(p); free(m); return 2000 + rc; }
    rc = 2100;
    for (i = 0; i < np; ++i) {
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sn;
        DISPLAYCONFIG_ROTATION old = p[i].targetInfo.rotation;
        ZeroMemory(&sn, sizeof(sn));
        sn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME; sn.header.size = sizeof(sn);
        sn.header.adapterId = p[i].sourceInfo.adapterId; sn.header.id = p[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&sn.header) != ERROR_SUCCESS || _wcsicmp(sn.viewGdiDeviceName, gdi)) continue;
        p[i].targetInfo.rotation = rot[orientation];
        idx = p[i].sourceInfo.modeInfoIdx;
        if (old >= DISPLAYCONFIG_ROTATION_IDENTITY && old <= DISPLAYCONFIG_ROTATION_ROTATE270 && (((UINT32)old - 1) ^ orientation) & 1 &&
                idx != DISPLAYCONFIG_PATH_MODE_IDX_INVALID && idx < nm && m[idx].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
            UINT32 t = m[idx].sourceMode.width; m[idx].sourceMode.width = m[idx].sourceMode.height; m[idx].sourceMode.height = t;
        }
        rc = SetDisplayConfig(np, p, nm, m, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES);
        rc = rc == ERROR_SUCCESS ? 0 : 3000 + rc;
        break;
    }
    free(p); free(m);
    return rc;
}


/* 1.0.3: which of a panel's candidate paths to use. The miniport accepts a path only from source N to target N
 * (q2q_disp_is_supported_vidpn, scripts/q2q_wddm_disp_w34.inc), and QDC_ALL_PATHS also lists each panel behind the other
 * source. other FALSE: the first candidate whose source id equals its target id, else the first candidate. other TRUE: the
 * first whose ids differ (only for the SDC_VALIDATE check). -1 when there is none. */
static int pick_candidate(const UINT32 *src, const UINT32 *tgt, int n, BOOL other)
{
    int i;
    for (i = 0; i < n; ++i) if ((src[i] == tgt[i]) != (other != FALSE)) return i;
    return other || n <= 0 ? -1 : 0;
}

/* Makes the wanted project panel (tag "#QJQ0660#" inner or "#QJQ0661#" cover) the only active one from the list of all paths,
 * first with the modes Windows remembers for it (SDC_TOPOLOGY_SUPPLIED), then letting Windows choose them.
 * 1.0.3: the query cannot fail on zero counts any more, the path is chosen by pick_candidate, every call is journaled, and
 * validateOther only runs SDC_VALIDATE on the panel's path from another source (evidence for the miniport question, changes
 * nothing).
 * 1.0.4: panel 0 inner, 1 cover. When the list does not name the panel (no monitor name, or the query fails as in fold5), the
 * known path of that panel is used: the same entry from the list if it is there ("listed by id"), else the copy ("known"). */
static LONG explicit_only(int panel, BOOL validateOther)
{
    static const WCHAR *tags[2] = { L"#QJQ0660#", L"#QJQ0661#" };
    ALLPATHS q;
    UINT32 i, total = 0, idx[16], src[16], tgt[16];
    DISPLAYCONFIG_PATH_INFO pick;
    const char *name = panel ? "cover" : "inner", *from = "listed";
    int n = 0, k = -1;
    LONG rc = query_all(&q), rcTopo;
    ZeroMemory(&pick, sizeof(pick));
    if (rc != ERROR_SUCCESS) {
        logf_("%s path: %s(QDC_ALL_PATHS) error %ld (size query %u paths %u modes, passed %u/%u)", name, query_call_name(q.call), rc, q.sizeP, q.sizeM,
            q.passP, q.passM);
    } else {
        for (i = 0; i < q.np && n < 16; ++i) {
            DISPLAYCONFIG_TARGET_DEVICE_NAME tn;
            if (!q.paths[i].targetInfo.targetAvailable) continue;
            ZeroMemory(&tn, sizeof(tn));
            tn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
            tn.header.size = sizeof(tn);
            tn.header.adapterId = q.paths[i].targetInfo.adapterId;
            tn.header.id = q.paths[i].targetInfo.id;
            if (DisplayConfigGetDeviceInfo(&tn.header) != ERROR_SUCCESS) continue;
            CharUpperBuffW(tn.monitorDevicePath, (DWORD)wcsnlen(tn.monitorDevicePath, ARRAYSIZE(tn.monitorDevicePath)));
            if (!wcsstr(tn.monitorDevicePath, tags[panel ? 1 : 0])) continue;
            idx[n] = i; src[n] = q.paths[i].sourceInfo.id; tgt[n] = q.paths[i].targetInfo.id; ++n;
        }
        total = q.np;
        k = pick_candidate(src, tgt, n, validateOther);
        if (k >= 0) pick = q.paths[idx[k]];
        else if (!validateOther && known[panel ? 1 : 0].valid)
            for (i = 0; i < q.np; ++i)
                if (same_path(&q.paths[i], &known[panel ? 1 : 0].path)) { pick = q.paths[i]; k = n; from = "listed by id"; break; }
        query_free(&q);
    }
    if (k < 0 && !validateOther && known[panel ? 1 : 0].valid) { pick = known[panel ? 1 : 0].path; k = n; from = "known"; }
    if (k < 0) {
        logf_("%s path: no %scandidate (query %ld, %u paths, %d for this panel, none known)", name, validateOther ? "other-source " : "", rc, total, n);
        return rc != ERROR_SUCCESS ? rc : ERROR_NOT_FOUND;
    }
    pick.flags = DISPLAYCONFIG_PATH_ACTIVE;
    pick.sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    pick.targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    if (validateOther) {
        rc = SetDisplayConfig(1, &pick, 0, NULL, SDC_VALIDATE | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES);
        logf_("check: SDC_VALIDATE|SDC_USE_SUPPLIED_DISPLAY_CONFIG|SDC_ALLOW_CHANGES %s from source %u to target %u (the pairing the miniport refuses) result %ld",
            name, pick.sourceInfo.id, pick.targetInfo.id, rc);
        return rc;
    }
    rcTopo = rc = SetDisplayConfig(1, &pick, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_SUPPLIED | SDC_ALLOW_PATH_ORDER_CHANGES);
    if (rc != ERROR_SUCCESS)
        rc = SetDisplayConfig(1, &pick, 0, NULL, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES | SDC_SAVE_TO_DATABASE);
    if (rcTopo == ERROR_SUCCESS)
        logf_("%s path: source %u -> target %u (%s, available %d; %d named candidates, %u paths): SDC_TOPOLOGY_SUPPLIED result 0", name,
            pick.sourceInfo.id, pick.targetInfo.id, from, pick.targetInfo.targetAvailable, n, total);
    else
        logf_("%s path: source %u -> target %u (%s, available %d; %d named candidates, %u paths): SDC_TOPOLOGY_SUPPLIED result %ld, "
            "SDC_USE_SUPPLIED_DISPLAY_CONFIG|SDC_ALLOW_CHANGES|SDC_SAVE_TO_DATABASE result %ld", name, pick.sourceInfo.id, pick.targetInfo.id, from,
            pick.targetInfo.targetAvailable, n, total, rcTopo, rc);
    return rc;
}

/* 1.2.0: the external policy. set: bit 0 inner, bit 1 cover, bit 2 another monitor connected; ext: Parameters\External.
 * 0 nothing to do, 1 the external only (folded), 2 the inner panel + the external (open), 3 (1.2.1, bit 2) the cover + the
 * external (folded). 1.2.2: caseClosed (debounced cover-case hall) turns 3 into 1; it never acts without the external.
 * Pure; host self-tested. */
static int ext_policy(int set, DWORD ext, int caseClosed)
{
    if (set == 6 && (ext & 1)) return ((ext & 4) && !caseClosed) ? 3 : 1;
    if (set == 7 && (ext & 2)) return 2;
    return 0;
}

/* 1.5.3: the policy from the fold sensor. kmdFolded: the miniport's published fold state (1 folded, 0 open, -1 unknown).
 * Folded with the cover absent (the case closed over it: the miniport reports the cover disconnected) = set 6 with the case closed
 * (the external only); open with the cover absent = set 7 (the inner panel + the external). Pure; host self-tested. */
static int ext_policy_fold(int set, int kmdFolded, DWORD ext, int caseClosed)
{
    if (set == 4 && kmdFolded == 1) return ext_policy(6, ext, 1);
    if (set == 5 && kmdFolded != 1) return ext_policy(7, ext, caseClosed);
    return ext_policy(set, ext, caseClosed);
}

/* 1.2.2: the cover-case hall as q2qbatt 0.3.15 publishes it (volatile; the agent runs with the service's SYSTEM token).
 * 1 closed, 0 open; -1 absent (older q2qbatt) or not 0/1. */
#define LIVE_KEY L"SYSTEM\\CurrentControlSet\\Enum\\ACPI\\Q2QC0B02\\1\\Device Parameters\\Q2qLive"
#define CASE_DEBOUNCE_MS 600
static int case_closed_raw(void)
{
    DWORD v = reg_dword(HKEY_LOCAL_MACHINE, LIVE_KEY, L"CaseClosed", 0xFFFFFFFF);
    return v == 1 ? 1 : v == 0 ? 0 : -1;
}

/* 1.2.2: debounce. raw -1 counts as open. The state changes only after raw has kept the other value for CASE_DEBOUNCE_MS;
 * returns 1 on a change. Pure; host self-tested. */
static int case_debounce(int raw, ULONGLONG now, int *state, int *cand, ULONGLONG *since)
{
    if (raw < 0) raw = 0;
    if (raw != *cand) { *cand = raw; *since = now; return 0; }
    if (raw != *state && now - *since >= CASE_DEBOUNCE_MS) { *state = raw; return 1; }
    return 0;
}

/* 1.2.0: lights the external monitor alone (withInner FALSE) or with the inner panel (withInner TRUE) and nothing else. Each
 * path from source N to target N when listed (pick_candidate); the external is the first monitor that is not a project panel
 * and has an available target. The inner panel's path goes first (it becomes the primary with SDC_ALLOW_CHANGES). */
/* 1.2.1: makes the active path to the external monitor `ext` the primary: its source mode is moved to (0,0) and every other
 * source mode is shifted by the same offset (the layout is kept), applied and saved to the database. 0 when already primary. */
static LONG external_primary(const WCHAR *ext)
{
    ALLPATHS q;
    UINT32 i, m = 0xFFFFFFFF;
    LONG rc = query_paths(QDC_ONLY_ACTIVE_PATHS, &q), dx, dy;
    if (rc != ERROR_SUCCESS) { logf_("external primary: %s(QDC_ONLY_ACTIVE_PATHS) error %ld", query_call_name(q.call), rc); return rc; }
    for (i = 0; i < q.np && m == 0xFFFFFFFF; ++i) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME tn;
        if (!(q.paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;
        ZeroMemory(&tn, sizeof(tn));
        tn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        tn.header.size = sizeof(tn);
        tn.header.adapterId = q.paths[i].targetInfo.adapterId;
        tn.header.id = q.paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&tn.header) != ERROR_SUCCESS || !tn.monitorDevicePath[0]) continue;
        CharUpperBuffW(tn.monitorDevicePath, (DWORD)wcsnlen(tn.monitorDevicePath, ARRAYSIZE(tn.monitorDevicePath)));
        if (wcsncmp(ext, tn.monitorDevicePath, 159)) continue;
        m = q.paths[i].sourceInfo.modeInfoIdx;
    }
    if (m >= q.nm || q.modes[m].infoType != DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) {
        logf_("external primary: no active source mode for %ls (%u paths, %u modes)", ext, q.np, q.nm);
        query_free(&q);
        return ERROR_NOT_FOUND;
    }
    dx = q.modes[m].sourceMode.position.x; dy = q.modes[m].sourceMode.position.y;
    if (!dx && !dy) { logf_("external primary: already at (0,0)"); query_free(&q); return ERROR_SUCCESS; }
    for (i = 0; i < q.nm; ++i)
        if (q.modes[i].infoType == DISPLAYCONFIG_MODE_INFO_TYPE_SOURCE) { q.modes[i].sourceMode.position.x -= dx; q.modes[i].sourceMode.position.y -= dy; }
    rc = SetDisplayConfig(q.np, q.paths, q.nm, q.modes, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES | SDC_SAVE_TO_DATABASE);
    logf_("external primary: source at (%ld,%ld) moved to (0,0), others shifted: result %ld", dx, dy, rc);
    query_free(&q);
    return rc;
}

static LONG explicit_external(int panel) /* 1.2.1: 0 the external only, 1 + the inner panel, 2 + the cover (external first, primary) */
{
    ALLPATHS q;
    UINT32 i, idxE[16], srcE[16], tgtE[16], idxI[16], srcI[16], tgtI[16];
    DISPLAYCONFIG_PATH_INFO pick[2];
    WCHAR ext[160];
    int nE = 0, nI = 0, kE, kI = -1, n = 0;
    LONG rc = query_all(&q), rcTopo;
    const BOOL withInner = panel != 0; /* 1.2.1: the panel taken next to the external (inner or cover) */
    const char *what = panel == 2 ? "cover + external" : panel ? "inner + external" : "external only";
    const WCHAR *mine = panel == 2 ? L"#QJQ0661#" : L"#QJQ0660#", *other = panel == 2 ? L"#QJQ0660#" : L"#QJQ0661#";
    ext[0] = 0;
    if (rc != ERROR_SUCCESS) {
        logf_("%s: %s(QDC_ALL_PATHS) error %ld", what, query_call_name(q.call), rc);
        return rc;
    }
    for (i = 0; i < q.np; ++i) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME tn;
        BOOL inner;
        if (!q.paths[i].targetInfo.targetAvailable) continue;
        ZeroMemory(&tn, sizeof(tn));
        tn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        tn.header.size = sizeof(tn);
        tn.header.adapterId = q.paths[i].targetInfo.adapterId;
        tn.header.id = q.paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&tn.header) != ERROR_SUCCESS || !tn.monitorDevicePath[0]) continue;
        CharUpperBuffW(tn.monitorDevicePath, (DWORD)wcsnlen(tn.monitorDevicePath, ARRAYSIZE(tn.monitorDevicePath)));
        if (wcsstr(tn.monitorDevicePath, other)) continue;
        inner = wcsstr(tn.monitorDevicePath, mine) != NULL; /* 1.2.1: inner = the chosen panel */
        if (inner) {
            if (nI < 16) { idxI[nI] = i; srcI[nI] = q.paths[i].sourceInfo.id; tgtI[nI] = q.paths[i].targetInfo.id; ++nI; }
        } else {
            if (!ext[0]) (void)StringCchCopyNW(ext, ARRAYSIZE(ext), tn.monitorDevicePath, 159);
            else if (wcsncmp(ext, tn.monitorDevicePath, 159)) continue; /* the first external monitor only */
            if (nE < 16) { idxE[nE] = i; srcE[nE] = q.paths[i].sourceInfo.id; tgtE[nE] = q.paths[i].targetInfo.id; ++nE; }
        }
    }
    kE = pick_candidate(srcE, tgtE, nE, FALSE);
    if (withInner) kI = pick_candidate(srcI, tgtI, nI, FALSE);
    if (kE < 0 || (withInner && kI < 0)) {
        logf_("%s: no candidate (%u paths, %d external, %d inner)", what, q.np, nE, nI);
        query_free(&q);
        return ERROR_NOT_FOUND;
    }
    if (panel == 2) { pick[n++] = q.paths[idxE[kE]]; pick[n++] = q.paths[idxI[kI]]; } /* 1.2.1: external first */
    else {
    if (withInner) pick[n++] = q.paths[idxI[kI]];
    pick[n++] = q.paths[idxE[kE]];
    }
    if (n == 2 && pick[0].sourceInfo.id == pick[1].sourceInfo.id) {
        logf_("%s: inner and external would share source %u: not applied", what, pick[0].sourceInfo.id);
        query_free(&q);
        return ERROR_INVALID_PARAMETER;
    }
    query_free(&q);
    for (i = 0; i < (UINT32)n; ++i) {
        pick[i].flags = DISPLAYCONFIG_PATH_ACTIVE;
        pick[i].sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
        pick[i].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    }
    rcTopo = rc = SetDisplayConfig((UINT32)n, pick, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_SUPPLIED | SDC_ALLOW_PATH_ORDER_CHANGES);
    if (rc != ERROR_SUCCESS)
        rc = SetDisplayConfig((UINT32)n, pick, 0, NULL, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES | SDC_SAVE_TO_DATABASE);
    logf_("%s: external %ls source %u -> target %u%s%u%s%u: SDC_TOPOLOGY_SUPPLIED result %ld%s%ld", what, ext, pick[panel == 2 ? 0 : n - 1].sourceInfo.id,
        pick[panel == 2 ? 0 : n - 1].targetInfo.id, withInner ? ", panel source " : "", withInner ? pick[panel == 2 ? 1 : 0].sourceInfo.id : 0, withInner ? " -> target " : "",
        withInner ? pick[panel == 2 ? 1 : 0].targetInfo.id : 0, rcTopo, rcTopo == ERROR_SUCCESS ? "" : ", SDC_USE_SUPPLIED_DISPLAY_CONFIG|SDC_ALLOW_CHANGES|SDC_SAVE_TO_DATABASE result ",
        rcTopo == ERROR_SUCCESS ? 0 : rc);
    if (panel == 2 && rc == ERROR_SUCCESS) rc = external_primary(ext); /* 1.2.1 */
    return rc;
}

/* 1.0.4: the same panel through the GDI path: attach the known source's GDI device as the primary at (0,0) with its registry
 * (else first) mode, then apply. Another route in win32k than SetDisplayConfig, tried when that one fails. */
/* 1.3.0: the cover the only active path, source 1 -> target 1 from QDC_ALL_PATHS, Windows picks the modes, NOT saved to the database
 * (the pair inner + cover keeps its stored "inner only" for an unfold with a hot-plug). */
static LONG cover_only_nosave(void)
{
    ALLPATHS q;
    UINT32 i;
    LONG rc = query_all(&q);
    DISPLAYCONFIG_PATH_INFO pick;
    int found = 0;
    if (rc != ERROR_SUCCESS) return rc;
    for (i = 0; i < q.np && !found; ++i) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME tn;
        if (!q.paths[i].targetInfo.targetAvailable || q.paths[i].sourceInfo.id != q.paths[i].targetInfo.id) continue;
        ZeroMemory(&tn, sizeof(tn));
        tn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        tn.header.size = sizeof(tn);
        tn.header.adapterId = q.paths[i].targetInfo.adapterId;
        tn.header.id = q.paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&tn.header) != ERROR_SUCCESS) continue;
        CharUpperBuffW(tn.monitorDevicePath, (DWORD)wcsnlen(tn.monitorDevicePath, ARRAYSIZE(tn.monitorDevicePath)));
        if (!wcsstr(tn.monitorDevicePath, L"#QJQ0661#")) continue;
        pick = q.paths[i]; found = 1;
    }
    query_free(&q);
    if (!found) return ERROR_NOT_FOUND;
    pick.flags = DISPLAYCONFIG_PATH_ACTIVE;
    pick.sourceInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    pick.targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    return SetDisplayConfig(1, &pick, 0, NULL, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES);
}

static LONG gdi_attach(int panel)
{
    const WCHAR *gdi = known[panel ? 1 : 0].gdi;
    DEVMODEW dm;
    LONG rc, rc2;
    const char *how = "registry";
    if (!known[panel ? 1 : 0].valid || !gdi[0]) { logf_("%s GDI attach: no known source", panel ? "cover" : "inner"); return -103; }
    ZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    if (!EnumDisplaySettingsExW(gdi, ENUM_REGISTRY_SETTINGS, &dm, 0) || !dm.dmPelsWidth || !dm.dmPelsHeight) {
        ZeroMemory(&dm, sizeof(dm));
        dm.dmSize = sizeof(dm);
        how = "mode 0";
        if (!EnumDisplaySettingsExW(gdi, 0, &dm, 0)) { logf_("%s GDI attach %ls: no mode (error %lu)", panel ? "cover" : "inner", gdi, GetLastError()); return -104; }
    }
    dm.dmPosition.x = 0; dm.dmPosition.y = 0;
    dm.dmFields = DM_POSITION | DM_PELSWIDTH | DM_PELSHEIGHT;
    rc = ChangeDisplaySettingsExW(gdi, &dm, NULL, CDS_UPDATEREGISTRY | CDS_NORESET | CDS_SET_PRIMARY, NULL);
    rc2 = ChangeDisplaySettingsExW(NULL, NULL, NULL, 0, NULL);
    logf_("%s GDI attach %ls %lux%lu (%s mode): set %ld, apply %ld", panel ? "cover" : "inner", gdi, dm.dmPelsWidth, dm.dmPelsHeight, how, rc, rc2);
    return rc != DISP_CHANGE_SUCCESSFUL ? rc : rc2;
}

/* 1.5.5: validate-only re-apply of the active configuration, as queried and with identity scaling (see the header) */
static void probe_reapply(const char *tag)
{
    ALLPATHS q;
    UINT32 i;
    LONG rc = query_paths(QDC_ONLY_ACTIVE_PATHS, &q), r1, r2;
    char buf[512];
    size_t used = 0;
    if (rc != ERROR_SUCCESS) { logf_("reapply %s: query %ld", tag, rc); return; }
    buf[0] = 0;
    for (i = 0; i < q.np && used < sizeof(buf) - 64; ++i)
        used += (size_t)sprintf_s(buf + used, sizeof(buf) - used, " [%u->%u scaling %d rotation %d refresh %u/%u tech %d]",
            q.paths[i].sourceInfo.id, q.paths[i].targetInfo.id, (int)q.paths[i].targetInfo.scaling, (int)q.paths[i].targetInfo.rotation,
            q.paths[i].targetInfo.refreshRate.Numerator, q.paths[i].targetInfo.refreshRate.Denominator, (int)q.paths[i].targetInfo.outputTechnology);
    r1 = SetDisplayConfig(q.np, q.paths, q.nm, q.modes, SDC_VALIDATE | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    for (i = 0; i < q.np; ++i) q.paths[i].targetInfo.scaling = DISPLAYCONFIG_SCALING_IDENTITY;
    r2 = SetDisplayConfig(q.np, q.paths, q.nm, q.modes, SDC_VALIDATE | SDC_USE_SUPPLIED_DISPLAY_CONFIG);
    logf_("reapply %s: %u paths%s; validate as queried = %ld, identity scaling = %ld", tag, q.np, buf, r1, r2);
    query_free(&q);
}

/* 1.5.6: inner-panel rate changes through CCD (see the header) */
static LONG rt_inner(ALLPATHS *q, UINT32 *pi)
{
    UINT32 i;
    for (i = 0; i < q->np; ++i) if ((q->paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE) && q->paths[i].targetInfo.id == 0) { *pi = i; return 0; }
    return -1;
}
static void rt_now(const char *tag)
{
    ALLPATHS q; UINT32 i;
    if (query_paths(QDC_ONLY_ACTIVE_PATHS, &q) != ERROR_SUCCESS) { logf_("ratetest %s: query failed", tag); return; }
    if (rt_inner(&q, &i) == 0 && q.paths[i].targetInfo.modeInfoIdx < q.nm) {
        DISPLAYCONFIG_VIDEO_SIGNAL_INFO *g = &q.modes[q.paths[i].targetInfo.modeInfoIdx].targetMode.targetVideoSignalInfo;
        logf_("ratetest %s: inner vsync %u/%u hsync %u/%u px %llu total %ux%u std 0x%x divider %u", tag, g->vSyncFreq.Numerator, g->vSyncFreq.Denominator,
            g->hSyncFreq.Numerator, g->hSyncFreq.Denominator, (unsigned long long)g->pixelRate, g->totalSize.cx, g->totalSize.cy,
            (unsigned)g->AdditionalSignalInfo.videoStandard, (unsigned)g->AdditionalSignalInfo.vSyncFreqDivider);
    }
    query_free(&q);
}
static LONG rt_set(UINT32 hz, int how, UINT32 flags, const char *tag)
{
    ALLPATHS q; UINT32 i; LONG rc;
    if (query_paths(QDC_ONLY_ACTIVE_PATHS, &q) != ERROR_SUCCESS || rt_inner(&q, &i) != 0 || q.paths[i].targetInfo.modeInfoIdx >= q.nm) { logf_("ratetest %s: no inner path", tag); return -1; }
    if (how == 3) {
        q.paths[i].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    } else {
        DISPLAYCONFIG_VIDEO_SIGNAL_INFO *g = &q.modes[q.paths[i].targetInfo.modeInfoIdx].targetMode.targetVideoSignalInfo;
        g->vSyncFreq.Numerator = hz; g->vSyncFreq.Denominator = 1;
        g->hSyncFreq.Numerator = g->totalSize.cy * hz; g->hSyncFreq.Denominator = 1;
        g->pixelRate = (UINT64)g->totalSize.cx * g->totalSize.cy * hz;
        if (how == 4) g->AdditionalSignalInfo.vSyncFreqDivider = 1;
        if (how == 5) g->AdditionalSignalInfo.videoStandard = 0;
    }
    q.paths[i].targetInfo.refreshRate.Numerator = hz; q.paths[i].targetInfo.refreshRate.Denominator = 1;
    rc = SetDisplayConfig(q.np, q.paths, q.nm, q.modes, flags);
    logf_("ratetest %s: SetDisplayConfig(form %d, %u Hz, flags 0x%x) = %ld", tag, how, hz, flags, rc);
    query_free(&q);
    Sleep(2500);
    rt_now(tag);
    return rc;
}
static void rate_test(void)
{
    const UINT32 settings = SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_SAVE_TO_DATABASE | SDC_ALLOW_CHANGES;
    rt_now("start");
    (void)rt_set(60, 1, settings, "1 settings-style"); (void)rt_set(120, 3, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES, "1 back");
    (void)rt_set(60, 2, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_SAVE_TO_DATABASE, "2 no ALLOW_CHANGES"); (void)rt_set(120, 3, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES, "2 back");
    (void)rt_set(60, 3, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES, "3 refreshRate only"); (void)rt_set(120, 3, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES, "3 back");
    (void)rt_set(60, 4, settings, "4 divider 1"); (void)rt_set(120, 3, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_ALLOW_CHANGES, "4 back");
    (void)rt_set(60, 5, settings, "5 videoStandard 0"); (void)rt_set(120, 3, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG | SDC_SAVE_TO_DATABASE | SDC_ALLOW_CHANGES, "5 back (saved)");
}

/* 1.5.4: the external monitor mode-change probe (see the header) */
static void probe_kmd(const char *tag)
{
    logf_("probe %s: KMD Sup22N %lu Ref %lu Hz %lu | Pin22N %lu Hz %lu | Commit2N %lu Hz %lu | ExtHzX100 %lu ExtW %lu ExtH %lu", tag,
        (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtSup22N", 0), (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtSup22Ref", 0),
        (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtSup22Hz", 0), (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtPin22N", 0),
        (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtPin22Hz", 0), (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtCommit2N", 0),
        (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtCommit2Hz", 0), (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtHzX100", 0),
        (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtW", 0), (unsigned long)reg_dword(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, L"ExtH", 0));
}
/* the active path of a monitor that is neither panel; its source's GDI name */
static int probe_ext_path(ALLPATHS *q, WCHAR *gdi)
{
    UINT32 i;
    for (i = 0; i < q->np; ++i) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME tn;
        DISPLAYCONFIG_SOURCE_DEVICE_NAME sn;
        if (!(q->paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE)) continue;
        ZeroMemory(&tn, sizeof(tn));
        tn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME; tn.header.size = sizeof(tn);
        tn.header.adapterId = q->paths[i].targetInfo.adapterId; tn.header.id = q->paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&tn.header) != ERROR_SUCCESS) continue;
        CharUpperBuffW(tn.monitorDevicePath, (DWORD)wcsnlen(tn.monitorDevicePath, ARRAYSIZE(tn.monitorDevicePath)));
        if (wcsstr(tn.monitorDevicePath, L"#QJQ0660#") || wcsstr(tn.monitorDevicePath, L"#QJQ0661#")) continue;
        ZeroMemory(&sn, sizeof(sn));
        sn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_SOURCE_NAME; sn.header.size = sizeof(sn);
        sn.header.adapterId = q->paths[i].sourceInfo.adapterId; sn.header.id = q->paths[i].sourceInfo.id;
        if (DisplayConfigGetDeviceInfo(&sn.header) == ERROR_SUCCESS) (void)StringCchCopyW(gdi, CCHDEVICENAME, sn.viewGdiDeviceName);
        return (int)i;
    }
    return -1;
}
static void probe_current(const WCHAR *gdi, const char *tag)
{
    DEVMODEW dm;
    ZeroMemory(&dm, sizeof(dm)); dm.dmSize = sizeof(dm);
    if (EnumDisplaySettingsExW(gdi, ENUM_CURRENT_SETTINGS, &dm, 0))
        logf_("probe %s: current %lux%lu @ %lu Hz", tag, (unsigned long)dm.dmPelsWidth, (unsigned long)dm.dmPelsHeight, (unsigned long)dm.dmDisplayFrequency);
    else logf_("probe %s: current mode not readable (%lu)", tag, GetLastError());
}
/* CCD: the external path to w x h (0 = unchanged) at hz (target mode left to Windows: modeInfoIdx invalid, refreshRate hz) */
static LONG probe_ccd(UINT32 w, UINT32 h, UINT32 hz, UINT32 flags, const char *tag)
{
    ALLPATHS q;
    WCHAR gdi[CCHDEVICENAME] = L"";
    LONG rc = query_paths(QDC_ONLY_ACTIVE_PATHS, &q);
    int i;
    if (rc != ERROR_SUCCESS) { logf_("probe %s: query %ld", tag, rc); return rc; }
    i = probe_ext_path(&q, gdi);
    if (i < 0) { query_free(&q); logf_("probe %s: no external path", tag); return -1; }
    if (w && h && q.paths[i].sourceInfo.modeInfoIdx < q.nm) {
        q.modes[q.paths[i].sourceInfo.modeInfoIdx].sourceMode.width = w;
        q.modes[q.paths[i].sourceInfo.modeInfoIdx].sourceMode.height = h;
    }
    q.paths[i].targetInfo.modeInfoIdx = DISPLAYCONFIG_PATH_MODE_IDX_INVALID;
    q.paths[i].targetInfo.refreshRate.Numerator = hz; q.paths[i].targetInfo.refreshRate.Denominator = 1;
    rc = SetDisplayConfig(q.np, q.paths, q.nm, q.modes, flags);
    logf_("probe %s: SetDisplayConfig(%ux%u @ %u, flags 0x%x) = %ld", tag, w, h, hz, flags, rc);
    if (rc != ERROR_SUCCESS) { /* the same with SDC_ALLOW_CHANGES */
        rc = SetDisplayConfig(q.np, q.paths, q.nm, q.modes, flags | SDC_ALLOW_CHANGES);
        logf_("probe %s: + SDC_ALLOW_CHANGES = %ld", tag, rc);
    }
    query_free(&q);
    return rc;
}
static LONG probe_cds(const WCHAR *gdi, DWORD w, DWORD h, DWORD f, DWORD flags, const char *tag)
{
    DEVMODEW dm;
    LONG rc;
    ZeroMemory(&dm, sizeof(dm)); dm.dmSize = sizeof(dm);
    dm.dmPelsWidth = w; dm.dmPelsHeight = h; dm.dmDisplayFrequency = f;
    dm.dmFields = DM_PELSWIDTH | DM_PELSHEIGHT | DM_DISPLAYFREQUENCY;
    rc = ChangeDisplaySettingsExW(gdi, &dm, NULL, flags, NULL);
    logf_("probe %s: ChangeDisplaySettingsEx(%lux%lu @ %lu, flags 0x%lx) = %ld", tag, (unsigned long)w, (unsigned long)h, (unsigned long)f, (unsigned long)flags, rc);
    return rc;
}
static LONG ext_mode_probe(void)
{
    ALLPATHS q;
    WCHAR gdi[CCHDEVICENAME] = L"";
    DEVMODEW cur, dm;
    DWORD i, n = 0, aw = 0, ah = 0, af = 0;
    char list[1024];
    size_t used = 0;
    LONG rc = query_paths(QDC_ONLY_ACTIVE_PATHS, &q);
    if (rc != ERROR_SUCCESS) { logf_("probe: query %ld", rc); return rc; }
    if (probe_ext_path(&q, gdi) < 0 || !gdi[0]) { query_free(&q); logf_("probe: no external path / GDI name"); return -1; }
    query_free(&q);
    ZeroMemory(&cur, sizeof(cur)); cur.dmSize = sizeof(cur);
    if (!EnumDisplaySettingsExW(gdi, ENUM_CURRENT_SETTINGS, &cur, 0)) { logf_("probe: current mode not readable"); return -2; }
    list[0] = 0;
    for (i = 0; ; ++i) {
        ZeroMemory(&dm, sizeof(dm)); dm.dmSize = sizeof(dm);
        if (!EnumDisplaySettingsExW(gdi, i, &dm, 0)) break;
        if (dm.dmBitsPerPel != 32) continue;
        ++n;
        if (used < sizeof(list) - 32) used += (size_t)sprintf_s(list + used, sizeof(list) - used, " %lux%lu@%lu", (unsigned long)dm.dmPelsWidth, (unsigned long)dm.dmPelsHeight, (unsigned long)dm.dmDisplayFrequency);
        if (dm.dmPelsWidth == cur.dmPelsWidth && dm.dmPelsHeight == cur.dmPelsHeight && dm.dmDisplayFrequency != cur.dmDisplayFrequency && !af) { aw = dm.dmPelsWidth; ah = dm.dmPelsHeight; af = dm.dmDisplayFrequency; }
    }
    if (!af) for (i = 0; ; ++i) { /* no other rate at this size: another size */
        ZeroMemory(&dm, sizeof(dm)); dm.dmSize = sizeof(dm);
        if (!EnumDisplaySettingsExW(gdi, i, &dm, 0)) break;
        if (dm.dmBitsPerPel == 32 && (dm.dmPelsWidth != cur.dmPelsWidth || dm.dmPelsHeight != cur.dmPelsHeight)) { aw = dm.dmPelsWidth; ah = dm.dmPelsHeight; af = dm.dmDisplayFrequency; break; }
    }
    { char g[64]; WideCharToMultiByte(CP_UTF8, 0, gdi, -1, g, sizeof(g), NULL, NULL);
      logf_("probe: external %s current %lux%lu @ %lu; %lu GDI modes:%s", g, (unsigned long)cur.dmPelsWidth, (unsigned long)cur.dmPelsHeight, (unsigned long)cur.dmDisplayFrequency, (unsigned long)n, list); }
    if (!af) { logf_("probe: no other mode to try"); return -3; }
    logf_("probe: target %lux%lu @ %lu", (unsigned long)aw, (unsigned long)ah, (unsigned long)af);
    probe_kmd("start");
    probe_reapply("external probe"); /* 1.5.5 */
    (void)probe_cds(gdi, aw, ah, af, CDS_TEST, "1 CDS_TEST");
    probe_kmd("after 1");
    (void)probe_ccd(aw == cur.dmPelsWidth ? 0 : aw, ah == cur.dmPelsHeight ? 0 : ah, af, SDC_VALIDATE | SDC_USE_SUPPLIED_DISPLAY_CONFIG, "2 CCD validate");
    probe_kmd("after 2");
    rc = probe_ccd(aw == cur.dmPelsWidth ? 0 : aw, ah == cur.dmPelsHeight ? 0 : ah, af, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG, "3 CCD apply");
    Sleep(3000); probe_current(gdi, "after 3"); probe_kmd("after 3");
    (void)probe_ccd(aw == cur.dmPelsWidth ? 0 : cur.dmPelsWidth, ah == cur.dmPelsHeight ? 0 : cur.dmPelsHeight, cur.dmDisplayFrequency, SDC_APPLY | SDC_USE_SUPPLIED_DISPLAY_CONFIG, "3b CCD back");
    Sleep(3000); probe_current(gdi, "after 3b");
    (void)probe_cds(gdi, aw, ah, af, 0, "4 CDS dynamic");
    Sleep(3000); probe_current(gdi, "after 4"); probe_kmd("after 4");
    (void)probe_cds(gdi, cur.dmPelsWidth, cur.dmPelsHeight, cur.dmDisplayFrequency, 0, "4b CDS dynamic back");
    Sleep(3000); probe_current(gdi, "after 4b");
    (void)probe_cds(gdi, aw, ah, af, CDS_UPDATEREGISTRY, "5 CDS registry");
    Sleep(3000); probe_current(gdi, "after 5"); probe_kmd("after 5");
    (void)probe_cds(gdi, cur.dmPelsWidth, cur.dmPelsHeight, cur.dmDisplayFrequency, CDS_UPDATEREGISTRY, "5b CDS registry back");
    Sleep(2000); probe_current(gdi, "end"); probe_kmd("end");
    return 0;
}

static DWORD WINAPI call_thread(void *param)
{
    CALL *c = (CALL *)param;
    c->desk = OpenInputDesktop(0, FALSE, GENERIC_ALL);
    if (c->desk) SetThreadDesktop(c->desk);
    if (c->op == 1) c->result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_INTERNAL);
    else if (c->op == 2) c->result = explicit_only(0, FALSE);
    else if (c->op == 4) c->result = explicit_only(1, FALSE);
    else if (c->op == 5) c->result = SetDisplayConfig(0, NULL, 0, NULL, SDC_APPLY | SDC_TOPOLOGY_EXTERNAL); /* 1.0.3 */
    else if (c->op == 6) c->result = explicit_only(1, TRUE);                                              /* 1.0.3: validate only */
    else if (c->op == 7) c->result = gdi_attach(1);                                                      /* 1.0.4 */
    else if (c->op == 8) c->result = gdi_attach(0);                                                      /* 1.0.4 */
    else if (c->op == 9) c->result = explicit_external(0);                                               /* 1.2.0 */
    else if (c->op == 10) c->result = explicit_external(1);                                              /* 1.2.0 */
    else if (c->op == 11) c->result = explicit_external(2);                                              /* 1.2.1: cover + external */
    else if (c->op == 12) c->result = cover_only_nosave();                                               /* 1.3.0 */
    else if (c->op == 20) c->result = ext_mode_probe();                                                  /* 1.5.4 */
    else if (c->op == 21) { probe_reapply("agent start"); c->result = 0; }                               /* 1.5.5 */
    else if (c->op == 22) { rate_test(); c->result = 0; }                                                /* 1.5.6 */
    else if (c->op == 3) {
        DEVMODEW dm;
        ZeroMemory(&dm, sizeof(dm));
        dm.dmSize = sizeof(dm);
        if (!EnumDisplaySettingsExW(c->gdi, ENUM_CURRENT_SETTINGS, &dm, 0)) c->result = -100;
        else if (dm.dmDisplayOrientation == c->orientation) c->result = DISP_CHANGE_SUCCESSFUL;
        else {
            if ((dm.dmDisplayOrientation ^ c->orientation) & 1) { DWORD t = dm.dmPelsWidth; dm.dmPelsWidth = dm.dmPelsHeight; dm.dmPelsHeight = t; }
            dm.dmDisplayOrientation = c->orientation;
            dm.dmFields = DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
            c->result = c->first = ChangeDisplaySettingsExW(c->gdi, &dm, NULL, CDS_UPDATEREGISTRY, NULL);
            if (c->result != DISP_CHANGE_SUCCESSFUL) { /* 1.5.1: dynamic (no registry / database), then CCD */
                c->result = c->dyn = ChangeDisplaySettingsExW(c->gdi, &dm, NULL, 0, NULL);
                if (c->result != DISP_CHANGE_SUCCESSFUL) {
                    c->ccd = rotate_ccd(c->gdi, c->orientation);
                    if (c->ccd == 0) c->result = DISP_CHANGE_SUCCESSFUL;
                }
            }
        }
    }
    return 0;
}

static LONG lastFirst, lastDyn, lastCcd; /* 1.5.1: sub-results of the last rotation call */
static LONG display_call(int op, const WCHAR *gdi, DWORD orientation)
{
    CALL c;
    HANDLE t;
    ZeroMemory(&c, sizeof(c));
    c.op = op; c.orientation = orientation; c.result = -101;
    if (gdi) (void)StringCchCopyW(c.gdi, ARRAYSIZE(c.gdi), gdi);
    t = CreateThread(NULL, 0, call_thread, &c, 0, NULL);
    if (!t) return -102;
    WaitForSingleObject(t, INFINITE);
    CloseHandle(t);
    if (c.desk) CloseDesktop(c.desk);
    lastFirst = c.first; lastDyn = c.dyn; lastCcd = c.ccd; /* 1.5.1 */
    return c.result;
}

static int current_orientation(const WCHAR *gdi)
{
    DEVMODEW dm;
    ZeroMemory(&dm, sizeof(dm));
    dm.dmSize = sizeof(dm);
    if (!gdi[0] || !EnumDisplaySettingsExW(gdi, ENUM_CURRENT_SETTINGS, &dm, 0)) return -1;
    return (int)dm.dmDisplayOrientation;
}

/* ---- accelerometer (Win32 Sensor API) ---- */
static ISensor *acc;
static ULONGLONG accNextOpen;

/* 1.5.0: accelerometer events (see the 1.5.0 note at the top). The sink is a static object (no lifetime to manage); the newest
 * sample is kept under accCs and numbered by accEvtSeq; the agent's tick uses a sample once. */
static CRITICAL_SECTION accCs;
static volatile LONG accEvtSeq, accEvtBad;
static LONG accEvtUsed;
static double accEvtG[3];
static BOOL accSink;
static ULONGLONG accSinkAt;
static BOOL acc_value(ISensorDataReport *rep, REFPROPERTYKEY key, double *out);
static HRESULT STDMETHODCALLTYPE sink_qi(ISensorEvents *This, REFIID riid, void **ppv)
{
    if (!ppv) return E_POINTER;
    if (IsEqualIID(riid, &IID_IUnknown) || IsEqualIID(riid, &IID_ISensorEvents)) { *ppv = This; return S_OK; }
    *ppv = NULL;
    return E_NOINTERFACE;
}
static ULONG STDMETHODCALLTYPE sink_addref(ISensorEvents *This) { (void)This; return 2; }
static ULONG STDMETHODCALLTYPE sink_release(ISensorEvents *This) { (void)This; return 1; }
static HRESULT STDMETHODCALLTYPE sink_state(ISensorEvents *This, ISensor *s, SensorState st) { (void)This; (void)s; (void)st; return S_OK; }
static HRESULT STDMETHODCALLTYPE sink_data(ISensorEvents *This, ISensor *s, ISensorDataReport *rep)
{
    double g[3];
    (void)This; (void)s;
    if (rep && acc_value(rep, &SENSOR_DATA_TYPE_ACCELERATION_X_G, &g[0]) && acc_value(rep, &SENSOR_DATA_TYPE_ACCELERATION_Y_G, &g[1]) &&
            acc_value(rep, &SENSOR_DATA_TYPE_ACCELERATION_Z_G, &g[2])) {
        EnterCriticalSection(&accCs);
        accEvtG[0] = g[0]; accEvtG[1] = g[1]; accEvtG[2] = g[2];
        InterlockedIncrement(&accEvtSeq);
        LeaveCriticalSection(&accCs);
    } else InterlockedIncrement(&accEvtBad);
    return S_OK;
}
static HRESULT STDMETHODCALLTYPE sink_event(ISensorEvents *This, ISensor *s, REFGUID id, IPortableDeviceValues *v) { (void)This; (void)s; (void)id; (void)v; return S_OK; }
static HRESULT STDMETHODCALLTYPE sink_leave(ISensorEvents *This, REFSENSOR_ID id) { (void)This; (void)id; return S_OK; }
static ISensorEventsVtbl sinkVtbl = { sink_qi, sink_addref, sink_release, sink_state, sink_data, sink_event, sink_leave };
static ISensorEvents sinkObj = { &sinkVtbl };

static void acc_close(void)
{
    if (acc) {
        if (accSink) {
            HRESULT hr = ISensor_SetEventSink(acc, NULL);
            logf_("accelerometer events off (0x%08lx): %ld samples, %ld unreadable, in %llu ms", (unsigned long)hr, (long)accEvtSeq, (long)accEvtBad,
                GetTickCount64() - accSinkAt);
            accSink = FALSE;
        }
        ISensor_Release(acc); acc = NULL;
    }
}

/* 1.2.3: the report interval of a sensor just opened (see the 1.2.3 note at the top) */
static ULONG sensor_ulong(ISensor *s, REFPROPERTYKEY key)
{
    PROPVARIANT v;
    ULONG r = (ULONG)-1;
    PropVariantInit(&v);
    if (SUCCEEDED(ISensor_GetProperty(s, key, &v)) && v.vt == VT_UI4) r = v.ulVal;
    PropVariantClear(&v);
    return r;
}

static void sensor_interval_ms(ISensor *s, const char *what, DWORD ms)
{
    ULONG mn = sensor_ulong(s, &SENSOR_PROPERTY_MIN_REPORT_INTERVAL), cur = sensor_ulong(s, &SENSOR_PROPERTY_CURRENT_REPORT_INTERVAL), want;
    IPortableDeviceValues *in = NULL, *res = NULL;
    HRESULT hr;
    if (!ms) { logf_("%s report interval: min %ld current %ld (AccIntervalMs 0: not set)", what, (long)mn, (long)cur); return; }
    want = ms;
    if (mn != (ULONG)-1 && want < mn) want = mn;
    hr = CoCreateInstance(&CLSID_PortableDeviceValues, NULL, CLSCTX_INPROC_SERVER, &IID_IPortableDeviceValues, (void **)&in);
    if (SUCCEEDED(hr)) hr = IPortableDeviceValues_SetUnsignedIntegerValue(in, &SENSOR_PROPERTY_CURRENT_REPORT_INTERVAL, want);
    if (SUCCEEDED(hr)) hr = ISensor_SetProperties(s, in, &res);
    if (res) IPortableDeviceValues_Release(res);
    if (in) IPortableDeviceValues_Release(in);
    logf_("%s report interval: min %ld current %ld -> asked %lu (0x%08lx), now %ld", what, (long)mn, (long)cur, want, (unsigned long)hr,
        (long)sensor_ulong(s, &SENSOR_PROPERTY_CURRENT_REPORT_INTERVAL));
}

static void sensor_interval(ISensor *s, const char *what) { sensor_interval_ms(s, what, p_accint); }

/* 1.5.0: change sensitivity of the accelerometer, the same value (g) on X, Y and Z */
static void acc_sensitivity(ISensor *s, DWORD mg)
{
    IPortableDeviceValues *in = NULL, *per = NULL, *res = NULL;
    HRESULT hr;
    if (!mg) return;
    hr = CoCreateInstance(&CLSID_PortableDeviceValues, NULL, CLSCTX_INPROC_SERVER, &IID_IPortableDeviceValues, (void **)&per);
    if (SUCCEEDED(hr)) hr = IPortableDeviceValues_SetFloatValue(per, &SENSOR_DATA_TYPE_ACCELERATION_X_G, (float)(mg / 1000.0));
    if (SUCCEEDED(hr)) hr = IPortableDeviceValues_SetFloatValue(per, &SENSOR_DATA_TYPE_ACCELERATION_Y_G, (float)(mg / 1000.0));
    if (SUCCEEDED(hr)) hr = IPortableDeviceValues_SetFloatValue(per, &SENSOR_DATA_TYPE_ACCELERATION_Z_G, (float)(mg / 1000.0));
    if (SUCCEEDED(hr)) hr = CoCreateInstance(&CLSID_PortableDeviceValues, NULL, CLSCTX_INPROC_SERVER, &IID_IPortableDeviceValues, (void **)&in);
    if (SUCCEEDED(hr)) hr = IPortableDeviceValues_SetIPortableDeviceValuesValue(in, &SENSOR_PROPERTY_CHANGE_SENSITIVITY, per);
    if (SUCCEEDED(hr)) hr = ISensor_SetProperties(s, in, &res);
    if (res) IPortableDeviceValues_Release(res);
    if (in) IPortableDeviceValues_Release(in);
    if (per) IPortableDeviceValues_Release(per);
    logf_("accelerometer change sensitivity %lu mg asked (0x%08lx)", (unsigned long)mg, (unsigned long)hr);
}

/* 1.5.0: open the accelerometer (acc_open) with the events sink; TRUE while the sink is set */
static BOOL acc_open(void);
static BOOL acc_events_on(void)
{
    HRESULT hr;
    if (accSink) return TRUE;
    if (!acc_open()) return FALSE;
    sensor_interval_ms(acc, "accelerometer (events)", p_accevtms);
    acc_sensitivity(acc, p_accevtsens);
    accEvtSeq = 0; accEvtBad = 0; accEvtUsed = 0;
    hr = ISensor_SetEventSink(acc, &sinkObj);
    accSink = SUCCEEDED(hr);
    accSinkAt = GetTickCount64();
    logf_("accelerometer events sink set (0x%08lx), AccEvtMs %lu AccEvtSensMg %lu", (unsigned long)hr, (unsigned long)p_accevtms, (unsigned long)p_accevtsens);
    if (!accSink) acc_close();
    return accSink;
}

static BOOL acc_open(void)
{
    ISensorManager *mgr = NULL;
    ISensorCollection *col = NULL;
    ULONG count = 0;
    HRESULT hr;
    if (acc) return TRUE;
    if (GetTickCount64() < accNextOpen) return FALSE;
    accNextOpen = GetTickCount64() + 3000;
    hr = CoCreateInstance(&CLSID_SensorManager, NULL, CLSCTX_INPROC_SERVER, &IID_ISensorManager, (void **)&mgr);
    if (FAILED(hr)) return FALSE;
    hr = ISensorManager_GetSensorsByType(mgr, &SENSOR_TYPE_ACCELEROMETER_3D, &col);
    if (SUCCEEDED(hr) && col && SUCCEEDED(ISensorCollection_GetCount(col, &count)) && count) (void)ISensorCollection_GetAt(col, 0, &acc);
    if (col) ISensorCollection_Release(col);
    ISensorManager_Release(mgr);
    if (acc) { logf_("accelerometer opened (%lu of that type)", count); sensor_interval(acc, "accelerometer"); }
    return acc != NULL;
}

static BOOL acc_value(ISensorDataReport *rep, REFPROPERTYKEY key, double *out)
{
    PROPVARIANT v;
    BOOL ok = FALSE;
    PropVariantInit(&v);
    if (SUCCEEDED(ISensorDataReport_GetSensorValue(rep, key, &v))) {
        if (v.vt == VT_R8) { *out = v.dblVal; ok = TRUE; }
        else if (v.vt == VT_R4) { *out = v.fltVal; ok = TRUE; }
    }
    PropVariantClear(&v);
    return ok;
}

static BOOL acc_read(double g[3])
{
    ISensorDataReport *rep = NULL;
    BOOL ok;
    if (!acc_open()) return FALSE;
    if (FAILED(ISensor_GetData(acc, &rep)) || !rep) { acc_close(); return FALSE; }
    ok = acc_value(rep, &SENSOR_DATA_TYPE_ACCELERATION_X_G, &g[0]) && acc_value(rep, &SENSOR_DATA_TYPE_ACCELERATION_Y_G, &g[1]) &&
        acc_value(rep, &SENSOR_DATA_TYPE_ACCELERATION_Z_G, &g[2]);
    ISensorDataReport_Release(rep);
    return ok;
}

/* gravity in the cover panel's native frame from the Windows reading (frame of the inner panel's native mode) */
static void cover_frame(const double w[3], DWORD frame, double c[3])
{
    c[0] = w[1]; c[1] = -w[0]; c[2] = w[2];
    if (frame & 1) { c[0] = -c[0]; c[2] = -c[2]; }
    if (frame & 2) { c[0] = -c[0]; c[1] = -c[1]; }
}

/* ---- 1.1.0: cover brightness while folded ----
 * Folded, Windows has no brightness device (its brightness interface belongs to the inner panel, which is disconnected), so
 * the Control Center slider is greyed and adaptive brightness does nothing on the cover. While only the cover is active the
 * agent picks a level and hands it to the miniport (wddm136port_covbr) through Parameters\Q2qCoverBr of Q2qA660Pnp
 * (bits 31:16 sequence, bit 8 enable, bits 6:0 level); the miniport applies it with its cover brightness path and journals
 * the panel read-back. Level: the user's Windows brightness (current power scheme, AC or DC); with "change brightness
 * automatically" on, a curve of the ambient light sensor shifted by that user level. At most one write a second, only on a
 * change of 3 or more (or any change after 10 s), and once on every fold. Parameters\CoverBrightness = 0 turns it off. */
#define KMD_PARAM_KEY L"SYSTEM\\CurrentControlSet\\Services\\Q2qA660Pnp\\Parameters"
static const GUID GUID_Q2Q_VIDEO_SUB = { 0x7516b95f, 0xf776, 0x4464, { 0x8c, 0x53, 0x06, 0x16, 0x7f, 0x40, 0xcc, 0x99 } };
static const GUID GUID_Q2Q_VIDEO_LEVEL = { 0xaded5e82, 0xb909, 0x4619, { 0x99, 0x49, 0xf5, 0xd7, 0x1d, 0xac, 0x0b, 0xcb } };
static const GUID GUID_Q2Q_VIDEO_ADAPT = { 0xfbd9aa66, 0x9553, 0x4097, { 0xba, 0x44, 0xed, 0x6e, 0x9d, 0x65, 0xea, 0xb8 } };
static ISensor *als;
static ULONGLONG alsNextOpen, covbrNext, covbrWriteAt;
static int covbrSent = -1, covbrLogs;
static DWORD covbrSeq;
static double alsLux = -1;
static int alsMissLogs; /* 1.4.0 */
static double coverLog = -1; /* 1.4.0: smoothed log10(lux + 1) of the cover sensor, -1 = none */
static ULONGLONG coverAlsAt, coverAlsNext, coverAlsLogAt;
static DWORD covbrUser = (DWORD)-1, covbrAdapt = (DWORD)-1;

/* 1.4.0: the device path of the cover-side light sensor (qcSensors v6) */
static BOOL is_cover_als_path(const WCHAR *p)
{
    static const WCHAR key[] = L"2EAC2A9A1071";
    size_t n = wcslen(p), k = ARRAYSIZE(key) - 1, i, j;
    for (i = 0; i + k <= n; ++i) {
        for (j = 0; j < k && towupper(p[i + j]) == key[j]; ++j) { }
        if (j == k) return TRUE;
    }
    return FALSE;
}

/* 1.4.0, pure (host self-tested): one smoothing step in log10(lux + 1); prev < 0 = no history; dt in ms */
static double als_smooth(double prev, double lux, ULONGLONG dt)
{
    double x = log10((lux < 0 ? 0 : lux) + 1.0), tau, a;
    if (prev < 0) return x;
    tau = x > prev ? 1500.0 : 4000.0;
    a = 1.0 - exp(-(double)dt / tau);
    return prev + (x - prev) * a;
}

static void als_close(void) { if (als) { ISensor_Release(als); als = NULL; } alsLux = -1; coverLog = -1; }

static BOOL als_lux(double *lux)
{
    ISensorDataReport *rep = NULL;
    PROPVARIANT v;
    BOOL ok = FALSE;
    if (!als) {
        ISensorManager *mgr = NULL;
        ISensorCollection *col = NULL;
        ULONG count = 0;
        if (GetTickCount64() < alsNextOpen) return FALSE;
        alsNextOpen = GetTickCount64() + 3000;
        ULONG i;
        if (FAILED(CoCreateInstance(&CLSID_SensorManager, NULL, CLSCTX_INPROC_SERVER, &IID_ISensorManager, (void **)&mgr))) return FALSE;
        if (SUCCEEDED(ISensorManager_GetSensorsByType(mgr, &SENSOR_TYPE_AMBIENT_LIGHT, &col)) && col) (void)ISensorCollection_GetCount(col, &count);
        /* 1.4.0: the cover-side sensor only (qcSensors v6: interface reference string ends in the STK3A9X SUID 2EAC2A9A1071) */
        for (i = 0; col && i < count && !als; ++i) {
            ISensor *s = NULL;
            PROPVARIANT pv;
            if (FAILED(ISensorCollection_GetAt(col, i, &s)) || !s) continue;
            PropVariantInit(&pv);
            if (SUCCEEDED(ISensor_GetProperty(s, &SENSOR_PROPERTY_DEVICE_PATH, &pv)) && pv.vt == VT_LPWSTR && pv.pwszVal && is_cover_als_path(pv.pwszVal)) {
                als = s; s = NULL;
                logf_("cover light sensor opened (%lu of that type, #%lu): %ls", count, i, pv.pwszVal);
            }
            PropVariantClear(&pv);
            if (s) ISensor_Release(s);
        }
        if (col) ISensorCollection_Release(col);
        ISensorManager_Release(mgr);
        if (!als) { if (alsMissLogs < 5) { ++alsMissLogs; logf_("no cover light sensor among %lu light sensors (qcSensors v6 needed)", count); } return FALSE; }
        sensor_interval(als, "cover light sensor");
    }
    if (FAILED(ISensor_GetData(als, &rep)) || !rep) { als_close(); return FALSE; }
    PropVariantInit(&v);
    if (SUCCEEDED(ISensorDataReport_GetSensorValue(rep, &SENSOR_DATA_TYPE_LIGHT_LEVEL_LUX, &v))) {
        if (v.vt == VT_R4) { *lux = v.fltVal; ok = TRUE; } else if (v.vt == VT_R8) { *lux = v.dblVal; ok = TRUE; }
    }
    PropVariantClear(&v);
    ISensorDataReport_Release(rep);
    return ok && *lux >= 0;
}

/* the user's level and the adaptive switch of the active power scheme, for the current power source */
static void user_brightness(DWORD *level, DWORD *adaptive)
{
    GUID *scheme = NULL;
    SYSTEM_POWER_STATUS ps;
    BOOL ac = !GetSystemPowerStatus(&ps) || ps.ACLineStatus != 0;
    *level = 50; *adaptive = 0;
    if (PowerGetActiveScheme(NULL, &scheme) != ERROR_SUCCESS || !scheme) return;
    if (ac) { (void)PowerReadACValueIndex(NULL, scheme, &GUID_Q2Q_VIDEO_SUB, &GUID_Q2Q_VIDEO_LEVEL, level); (void)PowerReadACValueIndex(NULL, scheme, &GUID_Q2Q_VIDEO_SUB, &GUID_Q2Q_VIDEO_ADAPT, adaptive); }
    else { (void)PowerReadDCValueIndex(NULL, scheme, &GUID_Q2Q_VIDEO_SUB, &GUID_Q2Q_VIDEO_LEVEL, level); (void)PowerReadDCValueIndex(NULL, scheme, &GUID_Q2Q_VIDEO_SUB, &GUID_Q2Q_VIDEO_ADAPT, adaptive); }
    LocalFree(scheme);
    if (*level > 100) *level = 100;
}

/* pure: the cover level from the user level and (adaptive) the ambient light; host self-tested */
static int cover_level_for(DWORD user, BOOL adaptive, double lux)
{
    double l;
    if (!adaptive || lux < 0) l = (double)user;
    else { /* 1.4.0: qcSensors' light response curve (11 % @ 0, 66 % @ 100, 100 % @ 500 lux), linear, + the user's offset */
        double c = lux <= 100.0 ? 11.0 + 0.55 * lux : lux <= 500.0 ? 66.0 + (lux - 100.0) * 34.0 / 400.0 : 100.0;
        l = c + ((double)user - 50.0) / 2.0;
    }
    if (l < 5.0) l = 5.0;
    if (l > 100.0) l = 100.0;
    return (int)(l + 0.5);
}

static void cover_brightness(ULONGLONG now)
{
    DWORD user, adaptive, v;
    double lux = -1;
    int want;
    HKEY k;
    LONG rc;
    if (now < covbrNext) return;
    covbrNext = now + 250; /* 1.3.1: was 1000; the slider reaches the cover through the power setting */
    user_brightness(&user, &adaptive);
    /* 1.1.1: the light sensor Windows uses sits on the inner side; folded it reads 0-6 lux whatever the room (user session of
     * 2026-11-29: 0.0 folded, 99.6 a second after the unfold), so the cover took 5-10 % and ignored the user's level. 1.4.0: with
     * automatic brightness on, the cover-side sensor (qcSensors v6) drives the cover; without it the user's level as it is. */
    if (adaptive && p_coveral) {
        DWORD sim = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"CoverLuxSim", 0);
        if (now >= coverAlsNext) {
            coverAlsNext = now + p_alspoll;
            if (sim) { if (als) { ISensor_Release(als); als = NULL; } lux = (double)(sim - 1); }
            else if (!als_lux(&lux)) lux = -1;
            if (lux >= 0) {
                coverLog = als_smooth(coverLog, lux, coverAlsAt ? now - coverAlsAt : 0);
                coverAlsAt = now;
                alsLux = pow(10.0, coverLog) - 1.0;
            }
            if (now >= coverAlsLogAt) {
                coverAlsLogAt = now + 5000;
                logf_("cover als%s raw %.1f smoothed %.1f -> level %d (user %lu)", sim ? " (CoverLuxSim)" : "", lux, alsLux,
                    cover_level_for(user, TRUE, alsLux), user);
            }
        }
    } else {
        if (als || coverLog >= 0) als_close();
        coverAlsAt = 0;
    }
    want = cover_level_for(user, adaptive && p_coveral && coverLog >= 0, alsLux);
    if (covbrSent >= 0 && want == covbrSent) return; /* 1.3.1: no 10 s hysteresis (the level is the user's, not a sensor's) */
    /* 1.4.0: a sensor-driven change needs 2 levels or 4 s; the user's level or the switch changing is applied at once */
    if (covbrSent >= 0 && user == covbrUser && adaptive == covbrAdapt && abs(want - covbrSent) < 2 && now - covbrWriteAt < 4000) return;
    covbrUser = user; covbrAdapt = adaptive;
    covbrSeq = (covbrSeq % 0x7fffU) + 1;
    v = (covbrSeq << 16) | 0x200U | 0x100U | (DWORD)want; /* 1.3.1: bit 9 = q2qfold owns the cover level while folded (KMD h4r6cv2) */
    rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, KMD_PARAM_KEY, 0, KEY_SET_VALUE, &k);
    if (rc == ERROR_SUCCESS) { rc = RegSetValueExW(k, L"Q2qCoverBr", 0, REG_DWORD, (const BYTE *)&v, sizeof(v)); RegCloseKey(k); }
    if (covbrLogs < 200 || covbrSent < 0) {
        ++covbrLogs;
        logf_("cover brightness %d -> %d (user %lu, adaptive %lu, lux %.1f) written 0x%08lx result %ld", covbrSent, want, user, adaptive, alsLux, v, rc);
    }
    if (rc == ERROR_SUCCESS) { covbrSent = want; covbrWriteAt = now; }
}

/* DMDO_* wanted for gravity c (g units) in the panel's native frame; cur is kept while flat or near a diagonal */
static int orientation_for(const double c[3], int cur)
{
    double ax = fabs(c[0]), ay = fabs(c[1]), major, minor;
    int cand;
    if (fabs(c[2]) > 0.85 || (ax < 0.35 && ay < 0.35)) return cur;
    if (ay >= ax) { cand = c[1] < 0 ? DMDO_DEFAULT : DMDO_180; major = ay; minor = ax; }
    else { cand = c[0] > 0 ? DMDO_90 : DMDO_270; major = ax; minor = ay; } /* 1.0.8: was c[0] < 0 */
    if (cand != cur && major < minor * 1.7) return cur; /* about 60 degrees before leaving the current one */
    return cand;
}

/* ---- rotation-lock icon while folded (1.0.2) ---- */
#define WM_TRAY (WM_APP + 7)
static HWND agentWnd;
static HICON trayIcon[2];
static int trayShown = -1; /* -1 hidden, 0 unlocked, 1 locked */
static UINT taskbarCreated;
static int trayFails, trayMsgs;

/* a filled disc with a Segoe Fluent Icons glyph (E755 rotation lock, E7AD rotate): readable on a dark and on a light taskbar */
static HICON make_icon(WCHAR glyph, COLORREF disc)
{
    const int n = 32;
    BITMAPINFO bi;
    ICONINFO ii;
    HDC screen = GetDC(NULL), dc = CreateCompatibleDC(screen);
    DWORD *px = NULL;
    HBITMAP color, mask, old;
    HFONT font, oldFont;
    HBRUSH brush;
    HICON icon;
    RECT r = { 0, 0, 32, 32 };
    int i;
    ZeroMemory(&bi, sizeof(bi));
    bi.bmiHeader.biSize = sizeof(bi.bmiHeader);
    bi.bmiHeader.biWidth = n; bi.bmiHeader.biHeight = -n; bi.bmiHeader.biPlanes = 1; bi.bmiHeader.biBitCount = 32;
    color = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void **)&px, NULL, 0);
    mask = CreateBitmap(n, n, 1, 1, NULL);
    if (!color || !mask || !px) { if (color) DeleteObject(color); if (mask) DeleteObject(mask); DeleteDC(dc); ReleaseDC(NULL, screen); return NULL; }
    old = (HBITMAP)SelectObject(dc, color);
    brush = CreateSolidBrush(disc);
    SelectObject(dc, brush);
    SelectObject(dc, GetStockObject(NULL_PEN));
    Ellipse(dc, 0, 0, n + 1, n + 1);
    font = CreateFontW(-20, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, L"Segoe Fluent Icons");
    oldFont = (HFONT)SelectObject(dc, font);
    SetBkMode(dc, TRANSPARENT);
    SetTextColor(dc, RGB(255, 255, 255));
    DrawTextW(dc, &glyph, 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOPREFIX);
    GdiFlush();
    for (i = 0; i < n * n; ++i) px[i] = (px[i] & 0x00FFFFFF) ? (px[i] | 0xFF000000) : 0; /* opaque where something was drawn */
    SelectObject(dc, oldFont); SelectObject(dc, old);
    DeleteObject(font); DeleteObject(brush);
    ZeroMemory(&ii, sizeof(ii));
    ii.fIcon = TRUE; ii.hbmColor = color; ii.hbmMask = mask;
    icon = CreateIconIndirect(&ii);
    DeleteObject(color); DeleteObject(mask); DeleteDC(dc); ReleaseDC(NULL, screen);
    return icon;
}

static void tray_set(int want) /* -1 hide, 0 unlocked, 1 locked */
{
    NOTIFYICONDATAW nd;
    BOOL spanish = PRIMARYLANGID(GetUserDefaultUILanguage()) == LANG_SPANISH;
    if (want == trayShown || !agentWnd) return;
    ZeroMemory(&nd, sizeof(nd));
    nd.cbSize = sizeof(nd);
    nd.hWnd = agentWnd;
    nd.uID = 1;
    if (want < 0) { BOOL del = Shell_NotifyIconW(NIM_DELETE, &nd); logf_("tray icon delete: %s", del ? "done" : "refused"); trayShown = -1; return; }
    if (!trayIcon[0]) trayIcon[0] = make_icon(0xE7AD, RGB(0, 95, 184));
    if (!trayIcon[1]) trayIcon[1] = make_icon(0xE755, RGB(196, 43, 28));
    nd.uFlags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
    nd.uCallbackMessage = WM_TRAY;
    nd.hIcon = trayIcon[want] ? trayIcon[want] : LoadIconW(NULL, IDI_APPLICATION);
    (void)StringCchCopyW(nd.szTip, ARRAYSIZE(nd.szTip), spanish ? (want ? L"Rotación bloqueada (tocar para desbloquear)" : L"Rotación automática (tocar para bloquear)")
        : (want ? L"Rotation locked (tap to unlock)" : L"Auto-rotation on (tap to lock)"));
    {   /* 1.0.7 (diagnostic): what the shell answered, and where it put the icon */
        DWORD msg = trayShown < 0 ? NIM_ADD : NIM_MODIFY, err;
        BOOL ok;
        SetLastError(0);
        ok = Shell_NotifyIconW(msg, &nd);
        err = GetLastError();
        if (!ok && trayShown >= 0) { msg = NIM_ADD; SetLastError(0); ok = Shell_NotifyIconW(NIM_ADD, &nd); err = GetLastError(); } /* explorer restarted */
        if (ok || trayFails < 8) {
            NOTIFYICONIDENTIFIER id;
            RECT rc = { 0, 0, 0, 0 };
            HRESULT hr;
            HWND shell = FindWindowW(L"Shell_TrayWnd", NULL);
            ZeroMemory(&id, sizeof(id));
            id.cbSize = sizeof(id); id.hWnd = agentWnd; id.uID = 1;
            hr = ok ? Shell_NotifyIconGetRect(&id, &rc) : E_FAIL;
            logf_("tray icon %s state %d: %s (error %lu), icon handles %p %p, taskbar window %p, rect hr 0x%lx %ld,%ld-%ld,%ld", msg == NIM_ADD ? "add" : "modify", want,
                ok ? "accepted" : "REFUSED", err, (void *)trayIcon[0], (void *)trayIcon[1], (void *)shell, (unsigned long)hr, rc.left, rc.top, rc.right, rc.bottom);
        }
        if (ok) { trayShown = want; trayFails = 0; } else ++trayFails;
    }
}

static void lock_toggle(void)
{
    HKEY k;
    DWORD now = reg_dword(HKEY_LOCAL_MACHINE, AUTOROT_KEY, L"Enable", 1), next = now ? 0 : 1;
    LONG rc = RegOpenKeyExW(HKEY_LOCAL_MACHINE, AUTOROT_KEY, 0, KEY_SET_VALUE, &k);
    if (rc == ERROR_SUCCESS) { rc = RegSetValueExW(k, L"Enable", 0, REG_DWORD, (const BYTE *)&next, sizeof(next)); RegCloseKey(k); }
    logf_("rotation lock toggled from the icon: Enable %lu -> %lu (result %ld)", now, next, rc);
}

/* ---- agent ---- */
static BOOL dirty = TRUE, displayOn = TRUE;
/* 1.5.2: folded = the cover connected and the inner panel absent, with or without an external monitor (set 2 or 6). Until 1.5.1 only
 * set 2 counted, so with a USB-C monitor (set 6) the cover never rotated and its brightness was not followed. */
static int is_folded_set(int set) { return set >= 0 && (set & 3) == 2; }
static DWORD cover_rot_sim(ULONGLONG now) /* 1.5.1: Parameters\CoverRotSim (test only), read at most once a second */
{
    static ULONGLONG simRead;
    static DWORD sim;
    if (now >= simRead) { simRead = now + 1000; sim = reg_dword(HKEY_LOCAL_MACHINE, PARAM_KEY, L"CoverRotSim", 0); }
    return (sim >= 1 && sim <= 4) ? sim : 0;
}
static int lastSet = -1, pendingDefault, defaultTries, rotCand = -1, rotCount;
static ULONGLONG lastChange, setChangeAt, nextPoll, nextSample, errSince;
static LONG lastErr;
static ULONGLONG zeroSince, zeroLast; /* 1.0.3: zero-path episode */
static int caseState, caseCand, caseRawLast = -2; /* 1.2.2: debounced cover-case hall (1 closed) */
static ULONGLONG foldExtRearm; /* 1.5.3: last re-arm of the folded + external policy */
static ULONGLONG caseSince;
static int zeroTries, zeroChecked, zeroNote;
static ULONGLONG rotCheckAt; /* 1.0.5: when to compare the inner panel's rotation with the database after an unfold */
static int rotCheckArm;
static KMDLIVE kmd = { -1, 0, 0, 0, 0 }; /* 1.3.0 */
static ULONGLONG kmdSeenAt, kmdSeenIt; /* 1.3.0: when the agent saw the last fold change (tick / interrupt-time ms) */
static int kmdTries, kmdDone, kmdLogged; /* 1.3.0: early cover-only attempts of this fold, in place, commit/flip journaled */
static int kmdKick; /* 1.3.1: the miniport's fold state changed in this tick */
#define ROTCHECK_MS 700     /* 1.0.5: after "default in place", so Windows' own rotation handling has run first */
#define FLAT_G 0.8          /* 1.0.5: |gravity along the screen normal| at or above this: the phone gives no orientation */

static void save_set(int set)
{
    HKEY k;
    DWORD v = (DWORD)set;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, STATE_KEY, 0, NULL, REG_OPTION_VOLATILE, KEY_SET_VALUE, NULL, &k, NULL) != ERROR_SUCCESS) return;
    RegSetValueExW(k, L"LastSet", 0, REG_DWORD, (const BYTE *)&v, sizeof(v));
    RegCloseKey(k);
}

static const char *op_name(int op)
{
    switch (op) {
    case 1: return "SDC_TOPOLOGY_INTERNAL";
    case 2: return "inner path";
    case 4: return "cover path";
    case 5: return "SDC_TOPOLOGY_EXTERNAL";
    case 7: return "cover GDI attach";
    case 8: return "inner GDI attach";
    case 9: return "external only";
    case 10: return "inner + external";
    }
    return "?";
}

/* 1.0.4: once per zero-path episode, what QDC_ALL_PATHS lists (s<source>>t<target>, A active, v available, panel by monitor
 * name): the evidence for "does Windows still see the cover target" when nothing is lit. */
static void dump_paths(void)
{
    ALLPATHS q;
    char text[420];
    size_t used = 0;
    UINT32 i;
    LONG rc = query_all(&q);
    text[0] = 0;
    if (rc != ERROR_SUCCESS) { logf_("path list: %s error %ld (size query %u/%u, passed %u/%u)", query_call_name(q.call), rc, q.sizeP, q.sizeM, q.passP, q.passM); return; }
    for (i = 0; i < q.np && i < 12; ++i) {
        DISPLAYCONFIG_TARGET_DEVICE_NAME tn;
        const char *tag = "-";
        ZeroMemory(&tn, sizeof(tn));
        tn.header.type = DISPLAYCONFIG_DEVICE_INFO_GET_TARGET_NAME;
        tn.header.size = sizeof(tn);
        tn.header.adapterId = q.paths[i].targetInfo.adapterId;
        tn.header.id = q.paths[i].targetInfo.id;
        if (DisplayConfigGetDeviceInfo(&tn.header) == ERROR_SUCCESS) {
            CharUpperBuffW(tn.monitorDevicePath, (DWORD)wcsnlen(tn.monitorDevicePath, ARRAYSIZE(tn.monitorDevicePath)));
            tag = wcsstr(tn.monitorDevicePath, L"#QJQ0660#") ? "inner" : wcsstr(tn.monitorDevicePath, L"#QJQ0661#") ? "cover" : tn.monitorDevicePath[0] ? "other" : "noname";
        } else tag = "noinfo";
        if (SUCCEEDED(StringCchPrintfA(text + used, ARRAYSIZE(text) - used, " s%u>t%u%s%s:%s", q.paths[i].sourceInfo.id, q.paths[i].targetInfo.id,
                (q.paths[i].flags & DISPLAYCONFIG_PATH_ACTIVE) ? "A" : "", q.paths[i].targetInfo.targetAvailable ? "v" : "", tag)))
            used = strlen(text);
    }
    logf_("path list: %u paths, %u modes (size query %u/%u, passed %u/%u):%s", q.np, q.nm, q.sizeP, q.sizeM, q.passP, q.passM, text);
    query_free(&q);
}

/* 1.0.3/1.0.4 zero-path recovery. fold4/fold5: folded from "PC screen only", the miniport disconnects the inner panel and
 * Windows commits a configuration with no path, kept until the unfold. In that state QDC_ALL_PATHS failed (1.0.1: 87, 1.0.3:
 * 122, the size query saying 0/0), so 1.0.3's recovery, which needed a working query, never ran. Here the empty state is
 * entered either way: query ok with no active path, or query failing with QDC_ONLY_ACTIVE_PATHS counting 0 (or failing too).
 * Which panels are connected comes from the list and from the present monitor devices (Plug and Play). After ZERO_SETTLE_MS
 * the panel the policy wants is lit, every attempt journaled:
 *   inner connected: SDC_TOPOLOGY_INTERNAL, inner path, inner GDI attach, in turn;
 *   else the cover:  cover path (listed or known, source 1 -> target 1), SDC_TOPOLOGY_EXTERNAL, cover GDI attach, in turn.
 * Other monitors do not stop it: with nothing lit there is no choice to keep. */
static void zero_path(const DISPLAYS *d, ULONGLONG now)
{
    static const int innerOps[3] = { 1, 2, 8 }, coverOps[3] = { 4, 5, 7 };
    BOOL pi = FALSE, pc = FALSE, inner, cover;
    LONG rcA = ERROR_SUCCESS;
    int act = d->error ? active_count(&rcA) : 0;
    CONFIGRET cm;
    nextPoll = now; /* keep looking every tick while it lasts */
    if (act > 0) { /* the query failed although something is lit: not the empty state */
        if (!zeroNote) { zeroNote = 1; logf_("display query failing with %d active paths (QDC_ONLY_ACTIVE_PATHS): no recovery", act); }
        return;
    }
    cm = monitors_present(&pi, &pc);
    inner = d->inner.present || pi;
    cover = d->cover.present || pc;
    if (!zeroSince) {
        zeroSince = now; zeroLast = 0; zeroTries = 0; zeroChecked = 0;
        logf_("no active path (display query %s): listed inner %d cover %d others %d; present monitors inner %d cover %d (cfgmgr %lu); "
            "QDC_ONLY_ACTIVE_PATHS %d (result %ld); known paths inner %d cover %d", d->error ? "failing" : "ok", d->inner.present, d->cover.present,
            d->others, pi, pc, (unsigned long)cm, act, rcA, known[0].valid, known[1].valid);
        dump_paths();
    }
    if (!(inner || cover) || !p_topology || zeroTries >= ZERO_TRIES || now - zeroSince < ZERO_SETTLE_MS || now - zeroLast < ZERO_GAP_MS ||
            now - lastChange < 300)
        return;
    {
        int op = inner ? innerOps[zeroTries % 3] : coverOps[zeroTries % 3];
        LONG rc;
        if (!inner && !zeroChecked) { zeroChecked = 1; (void)display_call(6, NULL, 0); }
        rc = display_call(op, NULL, 0);
        ++zeroTries;
        zeroLast = lastChange = GetTickCount64();
        logf_("zero-path recovery try %d of %d: %s result %ld, %llu ms into the episode", zeroTries, ZERO_TRIES, op_name(op), rc, zeroLast - zeroSince);
        if (rc != ERROR_SUCCESS && zeroTries == ZERO_TRIES) logf_("zero-path recovery: no tries left in this episode");
    }
}

/* 1.0.5: the inner panel's rotation in the database entry of the current configuration (QDC_DATABASE_CURRENT), as DMDO_*
 * (CCD rotation 1..4 = DMDO 0..3, as the cover shows: DMDO_90 set by this agent reads back as ROTATE90); -1 if none. */
static int db_inner_orientation(LONG *rc)
{
    UINT32 np = 0, nm = 0, i;
    DISPLAYCONFIG_PATH_INFO *p;
    DISPLAYCONFIG_MODE_INFO *m;
    DISPLAYCONFIG_TOPOLOGY_ID topo = DISPLAYCONFIG_TOPOLOGY_INTERNAL;
    int out = -1;
    *rc = GetDisplayConfigBufferSizes(QDC_DATABASE_CURRENT, &np, &nm);
    if (*rc != ERROR_SUCCESS || !known[0].valid) return -1;
    if (np < Q2Q_QDC_FLOOR_PATHS) np = Q2Q_QDC_FLOOR_PATHS;
    if (nm < Q2Q_QDC_FLOOR_MODES) nm = Q2Q_QDC_FLOOR_MODES;
    p = (DISPLAYCONFIG_PATH_INFO *)calloc(np, sizeof(*p));
    m = (DISPLAYCONFIG_MODE_INFO *)calloc(nm, sizeof(*m));
    if (!p || !m) { free(p); free(m); *rc = ERROR_OUTOFMEMORY; return -1; }
    *rc = QueryDisplayConfig(QDC_DATABASE_CURRENT, &np, p, &nm, m, &topo);
    for (i = 0; *rc == ERROR_SUCCESS && i < np; ++i) {
        const DISPLAYCONFIG_PATH_TARGET_INFO *t = &p[i].targetInfo, *k = &known[0].path.targetInfo;
        if (t->adapterId.LowPart != k->adapterId.LowPart || t->adapterId.HighPart != k->adapterId.HighPart || t->id != k->id) continue;
        if (t->rotation >= DISPLAYCONFIG_ROTATION_IDENTITY && t->rotation <= DISPLAYCONFIG_ROTATION_ROTATE270) out = (int)t->rotation - 1;
        break;
    }
    free(p); free(m);
    return out;
}

/* 1.0.5, once per unfold after the default "inner only" is in place. fold6: unfolding from Extend, Windows restores the Extend
 * entry of the pair, whose inner rotation is 90 degrees (saved 2026-11-27, still in the fold5 and fold6 hives); after
 * SDC_TOPOLOGY_INTERNAL the inner panel stayed at 90 degrees, while the database entry of that configuration holds 0 degrees
 * (fold4 and fold5 ended at 0). A live rotation that differs from the database is a temporary one (auto-rotation's own
 * rotations are not saved: the Extend entry kept 90 degrees although Extend showed 0 in fold5/fold6). When the phone gives no
 * orientation (lying flat, or no accelerometer) and rotation is not locked, nothing else sets the inner panel right, so the
 * agent sets the database rotation, once. Upright, Windows' auto-rotation decides; locked, the user's choice is kept. */
static int innerSeen = -1;
static ULONGLONG nextSeen; /* 1.0.6: the inner panel's orientation while the phone was last open and settled */

/* 1.0.6 (replaces the 1.0.5 comparison with the database, which fold7 showed to be useless: after SDC_TOPOLOGY_INTERNAL the
 * database entry itself holds the 90 degrees of the Extend transient). Once per unfold, after the default is in place, the
 * inner panel gets the orientation it should have: from the accelerometer when the phone is tilted enough to tell (the reading
 * is already in the inner panel's frame; same rule as the cover), otherwise, or when rotation is locked, the orientation it had
 * before the fold. Windows does not re-decide by itself here: it keeps whatever the restored configuration carried. */
static void inner_rotation_check(const DISPLAYS *d)
{
    LONG rcDb = ERROR_SUCCESS, rc;
    int cur = current_orientation(d->inner.gdi), db = db_inner_orientation(&rcDb), base, want;
    BOOL locked = reg_dword(HKEY_LOCAL_MACHINE, AUTOROT_KEY, L"Enable", 1) == 0;
    double w[3] = { 0, 0, 0 };
    BOOL got = acc_read(w);
    if (cur < 0) { logf_("inner rotation after unfold: current orientation unreadable"); return; }
    base = innerSeen >= 0 ? innerSeen : cur;
    want = (locked || !got) ? base : orientation_for(w, base);
    if (want == cur) {
        logf_("inner rotation after unfold: current %d is right (before the fold %d, database %d, locked %d, sensor %d gW=%.3f,%.3f,%.3f)", cur, innerSeen, db,
            locked, got, w[0], w[1], w[2]);
        return;
    }
    rc = display_call(3, d->inner.gdi, (DWORD)want);
    lastChange = GetTickCount64();
    logf_("inner rotation after unfold: %d -> %d result %ld (before the fold %d, database %d, locked %d, sensor %d gW=%.3f,%.3f,%.3f)", cur, want, rc, innerSeen,
        db, locked, got, w[0], w[1], w[2]);
}

/* 1.0.7 (diagnostic): what Windows itself thinks around an unfold. Simple device orientation (Windows' own aggregate sensor:
 * 0 not rotated, 1 90 CCW, 2 180, 3 270 CCW, 4 face up, 5 face down; -1 no reading), GetAutoRotationState, LastOrientation, the
 * inner panel's live orientation and the accelerometer: one line every 500 ms for 8 s after each unfold. */
static ISensor *simple;
static ULONGLONG diagUntil, diagNext;
static int simple_read(void)
{
    ISensorDataReport *rep = NULL;
    PROPVARIANT v;
    int out = -1;
    if (!simple) {
        ISensorManager *mgr = NULL;
        ISensorCollection *col = NULL;
        ULONG count = 0;
        if (FAILED(CoCreateInstance(&CLSID_SensorManager, NULL, CLSCTX_INPROC_SERVER, &IID_ISensorManager, (void **)&mgr))) return -1;
        if (SUCCEEDED(ISensorManager_GetSensorsByType(mgr, &SENSOR_TYPE_AGGREGATED_SIMPLE_DEVICE_ORIENTATION, &col)) && col &&
                SUCCEEDED(ISensorCollection_GetCount(col, &count)) && count) (void)ISensorCollection_GetAt(col, 0, &simple);
        if (col) ISensorCollection_Release(col);
        ISensorManager_Release(mgr);
        if (!simple) return -1;
    }
    if (FAILED(ISensor_GetData(simple, &rep)) || !rep) { ISensor_Release(simple); simple = NULL; return -1; }
    PropVariantInit(&v);
    if (SUCCEEDED(ISensorDataReport_GetSensorValue(rep, &SENSOR_DATA_TYPE_SIMPLE_DEVICE_ORIENTATION, &v)) && (v.vt == VT_UI4 || v.vt == VT_I4)) out = (int)v.ulVal;
    PropVariantClear(&v);
    ISensorDataReport_Release(rep);
    return out;
}

static void unfold_watch(const DISPLAYS *d, const char *what)
{
    double w[3] = { 0, 0, 0 };
    AR_STATE ar = (AR_STATE)0;
    BOOL arOk = GetAutoRotationState(&ar), got = acc_read(w);
    logf_("unfold watch (%s): inner %s orientation %d, cover %s, simple orientation %d, AR %s0x%x, LastOrientation %lu, Enable %lu, sensor %d gW=%.3f,%.3f,%.3f", what,
        d->inner.active ? "active" : "inactive", d->inner.active ? current_orientation(d->inner.gdi) : -1, d->cover.active ? "active" : "inactive", simple_read(),
        arOk ? "" : "(failed) ", (unsigned)ar, reg_dword(HKEY_LOCAL_MACHINE, AUTOROT_KEY, L"LastOrientation", 99), reg_dword(HKEY_LOCAL_MACHINE, AUTOROT_KEY, L"Enable", 99),
        got, w[0], w[1], w[2]);
}

/* 1.4.0: the inner-side light sensor stays Windows' default one (see the header) */
DEFINE_DEVPROPKEY(Q2Q_DEVPKEY_Sensor_IsPrimary, 0xd4247382, 0x969d, 0x4f24, 0xbb, 0x14, 0xfb, 0x96, 0x71, 0x87, 0x0b, 0xbf, 5);
static const GUID Q2Q_LIGHT_CLASS = { 0x97f115c8, 0x599a, 0x4153, { 0x88, 0x94, 0xd2, 0xd1, 0x28, 0x99, 0x91, 0x8a } };
static ULONGLONG primNext;
static int primLogs;
static void als_primary_fix(ULONGLONG now)
{
    ULONG len = 0;
    WCHAR *list = NULL, *p;
    int ifaces = 0, cover = 0;
    if (!p_alsprimary || now < primNext) return;
    primNext = now + 10000;
    if (CM_Get_Device_Interface_List_SizeW(&len, (LPGUID)&Q2Q_LIGHT_CLASS, NULL, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS || len < 2) return;
    list = (WCHAR *)calloc(len, sizeof(WCHAR));
    if (!list) return;
    if (CM_Get_Device_Interface_ListW((LPGUID)&Q2Q_LIGHT_CLASS, NULL, list, len, CM_GET_DEVICE_INTERFACE_LIST_PRESENT) != CR_SUCCESS) { free(list); return; }
    for (p = list; *p; p += wcslen(p) + 1) { ++ifaces; if (is_cover_als_path(p)) ++cover; }
    for (p = list; cover && ifaces > 1 && *p; p += wcslen(p) + 1) {
        DEVPROP_BOOLEAN want = is_cover_als_path(p) ? DEVPROP_FALSE : DEVPROP_TRUE, cur = 0;
        DEVPROPTYPE type = 0;
        ULONG size = sizeof(cur);
        CONFIGRET g = CM_Get_Device_Interface_PropertyW(p, &Q2Q_DEVPKEY_Sensor_IsPrimary, &type, (PBYTE)&cur, &size, 0), s = CR_SUCCESS;
        if (g == CR_SUCCESS && type == DEVPROP_TYPE_BOOLEAN && cur == want) continue;
        s = CM_Set_Device_Interface_PropertyW(p, &Q2Q_DEVPKEY_Sensor_IsPrimary, DEVPROP_TYPE_BOOLEAN, (PBYTE)&want, sizeof(want), 0);
        if (primLogs < 40) { ++primLogs; logf_("light sensor IsPrimary %d (get %lu type 0x%lx) -> %d set %lu: %ls", g == CR_SUCCESS ? (int)(cur != 0) : -1, (unsigned long)g, (unsigned long)type, want ? 1 : 0, (unsigned long)s, p); }
    }
    free(list);
}

static void agent_tick(void)
{
    ULONGLONG now = GetTickCount64();
    DISPLAYS d;
    int set, folded, innerRaw;
    als_primary_fix(now); /* 1.4.0 */
    if (!dirty && now < nextPoll && !pendingDefault && lastSet != 2 && kmd.folded != 1 && !rotCheckAt && now >= diagUntil) return;
    if (dirty || now >= nextPoll || pendingDefault) {
        dirty = FALSE;
        nextPoll = now + 1000;
    }
    query_displays(&d);
    if (p_foldearly) { /* 1.3.0: the miniport's published fold state */
        KMDLIVE k;
        kmd_live(&k);
        if (k.folded != kmd.folded || k.seq != kmd.seq) {
            int was = kmd.folded;
            ULONGLONG itNow = it_ms();
            kmdSeenAt = now; kmdSeenIt = itNow; kmdTries = 0; kmdDone = 0; kmdLogged = 0;
            logf_("KMD fold %d -> %d (seq %lu, decided at %lu ms, seen %lld ms later; inner %s%s, cover %s%s)", was, k.folded, k.seq, k.foldMs,
                (long long)(itNow - k.foldMs), d.inner.present ? "connected" : "absent", d.inner.active ? "+active" : "", d.cover.present ? "connected" : "absent",
                d.cover.active ? "+active" : "");
            kmd = k;
            kmdKick = 1; /* 1.3.1: the set change it causes skips the settle wait */
        } else { kmd.commitMs = k.commitMs; kmd.flipMs = k.flipMs; }
    }
    if (d.error) {
        /* fold3-fold5: with no active path at all (folded from "PC screen only") the query fails (87 in 1.0.1, 122 in 1.0.3).
         * 1.0.4: that is the empty state too, handled by the zero-path recovery (it checks with QDC_ONLY_ACTIVE_PATHS first). */
        if (d.error != lastErr) {
            logf_("display query error %ld from %s (size query %u paths %u modes, passed %u/%u; last set %d)", d.error, query_call_name(d.call), d.sizeP,
                d.sizeM, d.passP, d.passM, lastSet);
            lastErr = d.error; errSince = now;
        }
        zero_path(&d, now);
        return;
    }
    if (lastErr) { logf_("display query works again after %llu ms", now - errSince); lastErr = 0; zeroNote = 0; }
    innerRaw = d.inner.present;
    if (p_foldearly && kmd.folded == 1) d.inner.present = FALSE; /* 1.3.1: folded, the inner panel counts as absent */
    set = (d.inner.present ? 1 : 0) | (d.cover.present ? 2 : 0) | (d.others ? 4 : 0);
    folded = is_folded_set(set); /* 1.3.1: set counts the inner panel absent while the miniport says folded; 1.5.2: + an external monitor (set 6) */
    kmdKick = 0;
    tray_set(p_tray && folded && d.cover.active ? (reg_dword(HKEY_LOCAL_MACHINE, AUTOROT_KEY, L"Enable", 1) == 0 ? 1 : 0) : -1);
    if (set != lastSet) {
        read_params();
        logf_("panel set %d -> %d (inner %s%s, cover %s%s, others %d, %d active; External %lu)", lastSet, set, d.inner.present ? "connected" : "absent",
            d.inner.active ? "+active" : "", d.cover.present ? "connected" : "absent", d.cover.active ? "+active" : "", d.others, d.othersActive,
            (unsigned long)p_external);
        rotCheckArm = lastSet == 2 && set == 3; /* 1.0.5: an unfold */
        if (rotCheckArm) { diagUntil = now + 8000; diagNext = now + 500; unfold_watch(&d, "set change"); } /* 1.0.7 */
        rotCheckAt = 0;
        lastSet = set;
        save_set(set);
        setChangeAt = now;
        lastChange = kmdKick ? now - SETTLE_MS : now; /* 1.3.1 */
        pendingDefault = ((set == 3 && p_topology) || (p_topology && ext_policy_fold(set, kmd.folded, p_external, caseState))) ? 1 : 0; /* 1.2.0: sets 6/7; 1.5.3: 4/5 */
        defaultTries = 0;
        rotCand = -1; rotCount = 0;
        if (!d.active) zeroSince = 0; /* 1.0.3: a new set still without a path starts a new episode (fresh tries) */
    }
    {   /* 1.2.2: cover-case hall, debounced; in set 6 (folded + external) a change re-applies the external policy once */
        int raw = case_closed_raw();
        if (raw != caseRawLast) { logf_("cover case hall raw %d (q2qbatt Q2qLive CaseClosed; -1 = not published)", raw); caseRawLast = raw; }
        if (case_debounce(raw, now, &caseState, &caseCand, &caseSince)) {
            logf_("cover case %s (stable %d ms; set %d, External %lu)", caseState ? "CLOSED" : "open", CASE_DEBOUNCE_MS, set, (unsigned long)p_external);
            if (set == 6 && p_topology && (p_external & 5) == 5) {
                setChangeAt = now; pendingDefault = 1; defaultTries = 0;
                logf_("folded + external: %s", caseState ? "cover out of the topology (external only)" : "cover back (cover + external, external primary)");
            }
        }
    }
    /* 1.0.3/1.0.4 zero-path recovery (see zero_path): nothing lit at all */
    if (!d.active) { zero_path(&d, now); return; }
    if (zeroSince) {
        logf_("active path back %llu ms into the episode (%d recovery tries; inner %s, cover %s)", now - zeroSince, zeroTries,
            d.inner.active ? "active" : "inactive", d.cover.active ? "active" : "inactive");
        zeroSince = 0;
    }
    if (p_foldearly && kmd.folded == 1 && innerRaw && set == 2 && p_topology) { /* 1.3.0: folded, the inner panel still connected */
        if ((d.inner.active || !d.cover.active) && kmdTries < 6 && now - lastChange >= (kmdTries ? 150 : 0)) {
            LONG rc = display_call(12, NULL, 0);
            ++kmdTries;
            lastChange = GetTickCount64();
            logf_("fold early: cover only (supplied, not saved) result %ld, try %d, %llu ms after the agent saw the fold, %lld ms after the KMD decided",
                rc, kmdTries, lastChange - kmdSeenAt, (long long)(it_ms() - kmd.foldMs));
            if (rc != ERROR_SUCCESS && kmdTries >= 3) { rc = display_call(4, NULL, 0); logf_("fold early: cover path (explicit) result %ld", rc); }
            return;
        }
        if (!kmdDone && d.cover.active && !d.inner.active) {
            kmdDone = 1;
            logf_("fold early: cover only in place %llu ms after the agent saw the fold, %lld ms after the KMD decided", now - kmdSeenAt, (long long)(it_ms() - kmd.foldMs));
        }
        pendingDefault = 0;
    } else if (set == 3 && p_topology && now - setChangeAt < ENFORCE_MS && now - lastChange >= SETTLE_MS) {
        if (d.cover.active || !d.inner.active) {
            if (defaultTries < 6) {
                int op = (defaultTries & 1) ? 2 : 1;
                LONG rc = display_call(op, NULL, 0);
                ++defaultTries;
                lastChange = GetTickCount64();
                logf_("default applied (%s) result %ld, try %d, %llu ms after the set change", op == 1 ? "SDC_TOPOLOGY_INTERNAL" : "inner path only", rc,
                    defaultTries, lastChange - setChangeAt);
            }
        } else if (pendingDefault) {
            pendingDefault = 0;
            logf_("default in place: inner only, %llu ms after the set change", now - setChangeAt);
            if (rotCheckArm) { rotCheckArm = 0; rotCheckAt = now + ROTCHECK_MS; } /* 1.0.5 */
        }
    } else if (p_topology && ext_policy_fold(set, kmd.folded, p_external, caseState) == 1 && kmd.folded == 1 && d.inner.active && !pendingDefault &&
               now - lastChange >= 2000 && now - foldExtRearm >= 10000) {
        /* 1.5.3: folded + external, the external alone wanted, and the inner panel has a path again (Windows' own recall) */
        foldExtRearm = now; setChangeAt = now; pendingDefault = 1; defaultTries = 0;
        logf_("folded + external: the inner panel got a path again (set %d, cover %s), external only again", set, d.cover.active ? "active" : "inactive");
    } else if (p_topology && ext_policy_fold(set, kmd.folded, p_external, caseState) && now - setChangeAt < ENFORCE_MS && now - lastChange >= SETTLE_MS) {
        /* 1.2.0: folded or open with an external monitor (see the header) */
        int pol = ext_policy_fold(set, kmd.folded, p_external, caseState); /* 1.2.2: + the case; 1.5.3: the fold sensor */
        const char *pn = pol == 3 ? "cover + external" : pol == 1 ? "external only" : "inner + external";
        BOOL ok = pol == 3 ? (d.cover.active && !d.inner.active && d.othersActive > 0) : /* 1.2.1 */
                  (d.cover.active == FALSE && d.othersActive > 0 && (pol == 1 ? !d.inner.active : d.inner.active));
        if (!ok || (pol == 3 && defaultTries == 0)) { /* 1.2.1: cover + external is applied once even when lit, for the primary and modes */
            if (defaultTries < 6) {
                LONG rc = display_call(pol == 3 ? 11 : pol == 1 ? 9 : 10, NULL, 0);
                ++defaultTries;
                lastChange = GetTickCount64();
                logf_("external default applied (%s) result %ld, try %d, %llu ms after the set change", pn, rc,
                    defaultTries, lastChange - setChangeAt);
            }
        } else if (pendingDefault) {
            pendingDefault = 0;
            logf_("default in place: %s, %llu ms after the set change", pn, now - setChangeAt);
        }
    } else if (pendingDefault && now - setChangeAt >= ENFORCE_MS) {
        pendingDefault = 0;
        logf_("default window over (inner %s, cover %s, others active %d)", d.inner.active ? "active" : "inactive", d.cover.active ? "active" : "inactive",
            d.othersActive);
    }
    {   /* 1.5.4: the mode-change probe, once per external connection, 5 s after the set change with no default pending */
        static int probeArmed = 1, startCheck = 1;
        static ULONGLONG agentAt;
        if (!agentAt) agentAt = now;
        if (startCheck && p_probe && now - agentAt >= 10000) { startCheck = 0; (void)display_call(21, NULL, 0); if (p_probe == 2) { (void)display_call(22, NULL, 0); lastChange = GetTickCount64(); } } /* 1.5.5; 1.5.6 */
        if (!d.others) probeArmed = 1;
        else if (probeArmed && p_probe && d.othersActive > 0 && !pendingDefault && now - setChangeAt >= 5000 && now - lastChange >= 3000) {
            LONG rc;
            probeArmed = 0;
            logf_("probe: start (set %d)", set);
            rc = display_call(20, NULL, 0);
            lastChange = GetTickCount64();
            logf_("probe: done %ld", rc);
        }
    }
    if (diagUntil && now < diagUntil && now >= diagNext) { diagNext = now + 500; unfold_watch(&d, "every 500 ms"); } /* 1.0.7 */
    if (kmd.folded == 1 && !kmdLogged && kmd.flipMs && kmd.commitMs >= kmd.foldMs) { /* 1.3.0 */
        kmdLogged = 1;
        logf_("KMD fold timeline: cover commit +%ld ms, first cover flip +%ld ms after the KMD decided", (long)(kmd.commitMs - kmd.foldMs), (long)((kmd.flipMs & ~1UL) - kmd.foldMs));
    }
    /* 1.0.6: remember the inner panel's orientation while open and settled (not during the seconds after a set change) */
    if ((set & 1) && d.inner.active && !rotCheckArm && !rotCheckAt && now - setChangeAt >= ENFORCE_MS && now >= nextSeen) {
        int o = current_orientation(d.inner.gdi);
        nextSeen = now + 1000;
        if (o >= 0 && o != innerSeen) { innerSeen = o; }
    }
    if (rotCheckAt && now >= rotCheckAt) { /* 1.0.5: once per unfold, after the default */
        rotCheckAt = 0;
        if (set == 3 && d.inner.active && !d.cover.active) { unfold_watch(&d, "before the check"); inner_rotation_check(&d); unfold_watch(&d, "after the check"); }
    }
    /* folded with the cover panel left without a path (the pair was "PC screen only"): Windows does not light it by itself */
    if (set == 2 && !innerRaw && !d.cover.active && p_topology && now - lastChange >= 150 && defaultTries < 6) { /* 1.3.1: not with the inner connected */
        int op = (defaultTries & 1) ? 4 : 1;
        LONG rc = display_call(op, NULL, 0);
        ++defaultTries;
        lastChange = GetTickCount64();
        logf_("cover panel lit (%s) result %ld, try %d, %llu ms after the set change", op == 1 ? "SDC_TOPOLOGY_INTERNAL" : "cover path on", rc, defaultTries,
            lastChange - setChangeAt);
        return;
    }
    if (folded && d.cover.active && displayOn && p_covbr) cover_brightness(now); /* 1.1.0; 1.3.0: folded */
    else if (covbrSent >= 0 || als) { covbrSent = -1; als_close(); covbrUser = covbrAdapt = (DWORD)-1; coverAlsAt = 0; }
    /* folded: only the cover panel is connected */
    if (folded && d.cover.active && (displayOn || cover_rot_sim(now)) && p_rotation) { /* 1.3.0: folded; 1.5.1: the test value also with the display off */
        double w[3], c[3];
        int cur = current_orientation(d.cover.gdi), want;
        BOOL locked = reg_dword(HKEY_LOCAL_MACHINE, AUTOROT_KEY, L"Enable", 1) == 0;
        if (cur < 0) return;
        { /* 1.5.1: test only, Parameters\CoverRotSim = orientation + 1 replaces the accelerometer and the lock */
            static ULONGLONG simNext;
            DWORD sim = cover_rot_sim(now);
            if (sim >= 1 && sim <= 4) {
                if ((int)sim - 1 != cur && now >= simNext) {
                    LONG rc = display_call(3, d.cover.gdi, sim - 1);
                    simNext = now + 5000;
                    logf_("cover rotation (CoverRotSim) %d -> %lu result %ld (registry %ld, dynamic %ld, ccd %ld); now %d", cur, (unsigned long)(sim - 1), rc,
                        lastFirst, lastDyn, lastCcd, current_orientation(d.cover.gdi));
                    lastChange = GetTickCount64();
                }
                return;
            }
        }
        if (p_accevt) { /* 1.5.0: the newest sample of the events sink, each one used once */
            LONG seq;
            if (!acc_events_on()) return;
            EnterCriticalSection(&accCs);
            seq = accEvtSeq;
            w[0] = accEvtG[0]; w[1] = accEvtG[1]; w[2] = accEvtG[2];
            LeaveCriticalSection(&accCs);
            if (seq == accEvtUsed) return;
            accEvtUsed = seq;
        } else {
            if (accSink) acc_close(); /* AccEvents switched off while folded: back to polling */
            if (rotCand < 0 && now < accNextRead) return; /* 1.2.4: stable orientation -> one read every AccPollMs */
            if (!acc_read(w)) return;
            accNextRead = now + p_accpoll;
        }
        cover_frame(w, p_frame, c);
        want = orientation_for(c, cur);
        if (now >= nextSample) {
            nextSample = now + 5000;
            AR_STATE ar = (AR_STATE)0;
            BOOL arOk = GetAutoRotationState(&ar);
            logf_("folded sample gW=%.3f,%.3f,%.3f gC=%.3f,%.3f,%.3f orientation %d wanted %d locked %d AR %s0x%x (set %d; events %d: %ld samples)", w[0], w[1], w[2], c[0], c[1], c[2], cur, want,
                locked, arOk ? "" : "(failed) ", (unsigned)ar, set, accSink, (long)accEvtSeq);
        }
        if (locked || want == cur) { rotCand = -1; rotCount = 0; return; }
        if (want != rotCand) { rotCand = want; rotCount = 1; return; }
        if (++rotCount < 3) return;
        {
            LONG rc = display_call(3, d.cover.gdi, (DWORD)want);
            logf_("cover rotation %d -> %d result %ld (registry %ld, dynamic %ld, ccd %ld; gC=%.3f,%.3f,%.3f)", cur, want, rc, lastFirst, lastDyn, lastCcd, c[0], c[1], c[2]); /* 1.5.1 */
            rotCand = -1; rotCount = 0;
            lastChange = GetTickCount64();
        }
    } else if (acc && (!folded || accSink)) acc_close(); /* 1.5.0: no events while not rotating the cover (display off, Rotation 0) */
}

#define WM_KMDLIVE (WM_APP + 9) /* 1.3.0 */
static DWORD WINAPI kmd_watch(void *param) /* 1.3.0: wakes the agent when the miniport changes its Live key */
{
    HANDLE ev = CreateEventW(NULL, FALSE, FALSE, NULL);
    (void)param;
    if (!ev) return 1;
    for (;;) {
        HKEY k;
        if (RegOpenKeyExW(HKEY_LOCAL_MACHINE, KMD_LIVE_KEY, 0, KEY_NOTIFY | KEY_QUERY_VALUE, &k) != ERROR_SUCCESS) { Sleep(2000); continue; }
        for (;;) {
            if (RegNotifyChangeKeyValue(k, FALSE, REG_NOTIFY_CHANGE_LAST_SET, ev, TRUE) != ERROR_SUCCESS) break;
            WaitForSingleObject(ev, INFINITE);
            if (agentWnd) PostMessageW(agentWnd, WM_KMDLIVE, 0, 0);
        }
        RegCloseKey(k);
        Sleep(1000);
    }
}

static LRESULT CALLBACK agent_wnd(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    switch (m) {
    case WM_KMDLIVE:
        dirty = TRUE;
        agent_tick();
        return 0;
    case WM_DISPLAYCHANGE:
    case WM_DEVICECHANGE:
        dirty = TRUE;
        lastChange = GetTickCount64();
        return m == WM_DEVICECHANGE ? TRUE : 0;
    case WM_POWERBROADCAST:
        if (wp == PBT_POWERSETTINGCHANGE && lp) {
            const POWERBROADCAST_SETTING *s = (const POWERBROADCAST_SETTING *)lp;
            if (IsEqualGUID(&s->PowerSetting, &Q2Q_CONSOLE_DISPLAY_STATE) && s->DataLength >= sizeof(DWORD)) {
                displayOn = *(const DWORD *)s->Data != 0;
                dirty = TRUE;
            }
        }
        return TRUE;
    case WM_TRAY:
        if (trayMsgs < 40) { ++trayMsgs; logf_("tray message: event 0x%lx wparam 0x%llx", (unsigned long)LOWORD(lp), (unsigned long long)wp); } /* 1.0.7 */
        if (LOWORD(lp) == WM_LBUTTONUP) { lock_toggle(); dirty = TRUE; agent_tick(); }
        return 0;
    case WM_TIMER:
        agent_tick();
        return 0;
    case WM_ENDSESSION:
    case WM_CLOSE:
        PostQuitMessage(0);
        return 0;
    }
    if (taskbarCreated && m == taskbarCreated) { logf_("TaskbarCreated received (icon state was %d)", trayShown); trayShown = -1; dirty = TRUE; return 0; } /* explorer restarted: add the icon again */
    return DefWindowProcW(w, m, wp, lp);
}

static int agent_main(void)
{
    WNDCLASSW wc;
    HWND w;
    MSG msg;
    HANDLE one;
    role = "agent";
    InitializeCriticalSection(&accCs); /* 1.5.0 */
    read_params();
    one = CreateMutexW(NULL, FALSE, L"Local\\Q2qFoldAgent");
    if (!one || GetLastError() == ERROR_ALREADY_EXISTS) { logf_("another agent runs in this session: exit"); return 0; }
    if (FAILED(CoInitializeEx(NULL, COINIT_MULTITHREADED))) logf_("CoInitializeEx failed");
    lastSet = (int)reg_dword(HKEY_LOCAL_MACHINE, STATE_KEY, L"LastSet", (DWORD)-1);
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = agent_wnd;
    wc.hInstance = GetModuleHandleW(NULL);
    wc.lpszClassName = L"Q2qFoldAgent";
    if (!RegisterClassW(&wc)) { logf_("RegisterClass failed %lu", GetLastError()); return 1; }
    w = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, wc.lpszClassName, L"q2qfold", WS_POPUP, 0, 0, 0, 0, NULL, NULL, wc.hInstance, NULL);
    if (!w) { logf_("CreateWindow failed %lu", GetLastError()); return 1; }
    RegisterPowerSettingNotification(w, &Q2Q_CONSOLE_DISPLAY_STATE, DEVICE_NOTIFY_WINDOW_HANDLE);
    agentWnd = w;
    /* the shell runs at a lower integrity level than this agent: let exactly these two messages through */
    taskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");
    ChangeWindowMessageFilterEx(w, WM_TRAY, MSGFLT_ALLOW, NULL);
    if (taskbarCreated) ChangeWindowMessageFilterEx(w, taskbarCreated, MSGFLT_ALLOW, NULL);
    logf_("agent started session %lu, last set %d, Topology %lu Rotation %lu CoverFrame %lu", WTSGetActiveConsoleSessionId(), lastSet, p_topology, p_rotation, p_frame);
    SetTimer(w, 1, TICK_MS, NULL);
    if (p_foldearly) { HANDLE th = CreateThread(NULL, 0, kmd_watch, NULL, 0, NULL); if (th) CloseHandle(th); } /* 1.3.0 */
    while (GetMessageW(&msg, NULL, 0, 0) > 0) { TranslateMessage(&msg); DispatchMessageW(&msg); }
    tray_set(-1);
    acc_close();
    CoUninitialize();
    logf_("agent ends");
    return 0;
}

static int state_main(void)
{
    DISPLAYS d;
    double w[3] = { 0 }, c[3] = { 0 };
    BOOL got;
    read_params();
    p_log = 0;
    (void)CoInitializeEx(NULL, COINIT_MULTITHREADED);
    query_displays(&d);
    printf("query error %ld (%s) inner present %d active %d [%ls] cover present %d active %d [%ls] others %d active paths %d of %u (size query %u/%u, passed %u/%u)\n",
        d.error, d.error ? query_call_name(d.call) : "-", d.inner.present, d.inner.active, d.inner.gdi, d.cover.present, d.cover.active, d.cover.gdi,
        d.others, d.active, d.paths, d.sizeP, d.sizeM, d.passP, d.passM);
    {
        BOOL pi, pc;
        LONG rcA;
        int act = active_count(&rcA);
        CONFIGRET cm = monitors_present(&pi, &pc);
        printf("present monitors inner %d cover %d (cfgmgr %lu); QDC_ONLY_ACTIVE_PATHS %d (result %ld); known inner %d [%ls] cover %d [%ls]\n", pi, pc,
            (unsigned long)cm, act, rcA, known[0].valid, known[0].gdi, known[1].valid, known[1].gdi);
    }
    printf("orientation inner %d cover %d\n", current_orientation(d.inner.gdi), current_orientation(d.cover.gdi));
    accNextOpen = 0;
    got = acc_read(w);
    if (got) { Sleep(300); got = acc_read(w); }
    cover_frame(w, p_frame, c);
    printf("accelerometer %d gW=%.3f,%.3f,%.3f gC=%.3f,%.3f,%.3f cover orientation wanted %d\n", got, w[0], w[1], w[2], c[0], c[1], c[2], orientation_for(c, -1));
    printf("AutoRotation Enable %lu, Topology %lu Rotation %lu CoverFrame %lu LastSet %ld\n", reg_dword(HKEY_LOCAL_MACHINE, AUTOROT_KEY, L"Enable", 99), p_topology,
        p_rotation, p_frame, (long)reg_dword(HKEY_LOCAL_MACHINE, STATE_KEY, L"LastSet", (DWORD)-1));
    return 0;
}

/* ---- service ---- */
static SERVICE_STATUS_HANDLE svcHandle;
static SERVICE_STATUS svcStatus;
static HANDLE svcStop, svcSession, agentProcess, agentJob;
static DWORD agentSession = 0xFFFFFFFF;

static void svc_report(DWORD state, DWORD exitCode)
{
    svcStatus.dwServiceType = SERVICE_WIN32_OWN_PROCESS;
    svcStatus.dwCurrentState = state;
    svcStatus.dwWin32ExitCode = exitCode;
    svcStatus.dwControlsAccepted = state == SERVICE_RUNNING ? SERVICE_ACCEPT_STOP | SERVICE_ACCEPT_SHUTDOWN | SERVICE_ACCEPT_SESSIONCHANGE : 0;
    SetServiceStatus(svcHandle, &svcStatus);
}

static DWORD WINAPI svc_ctrl(DWORD control, DWORD type, LPVOID data, LPVOID context)
{
    (void)type; (void)data; (void)context;
    switch (control) {
    case SERVICE_CONTROL_STOP:
    case SERVICE_CONTROL_SHUTDOWN:
        svc_report(SERVICE_STOP_PENDING, NO_ERROR);
        SetEvent(svcStop);
        return NO_ERROR;
    case SERVICE_CONTROL_SESSIONCHANGE:
        SetEvent(svcSession);
        return NO_ERROR;
    case SERVICE_CONTROL_INTERROGATE:
        return NO_ERROR;
    }
    return ERROR_CALL_NOT_IMPLEMENTED;
}

static void agent_kill(void)
{
    if (agentProcess) {
        TerminateProcess(agentProcess, 0);
        WaitForSingleObject(agentProcess, 3000);
        CloseHandle(agentProcess);
        agentProcess = NULL;
    }
    agentSession = 0xFFFFFFFF;
}

static void enable_privilege(const WCHAR *name)
{
    HANDLE t;
    TOKEN_PRIVILEGES tp;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_ADJUST_PRIVILEGES | TOKEN_QUERY, &t)) return;
    tp.PrivilegeCount = 1;
    tp.Privileges[0].Attributes = SE_PRIVILEGE_ENABLED;
    if (LookupPrivilegeValueW(NULL, name, &tp.Privileges[0].Luid)) AdjustTokenPrivileges(t, FALSE, &tp, 0, NULL, NULL);
    CloseHandle(t);
}

static DWORD agent_start(DWORD session)
{
    HANDLE self = NULL, token = NULL;
    WCHAR exe[MAX_PATH], cmd[MAX_PATH + 32], desktop[] = L"winsta0\\default";
    STARTUPINFOW si;
    PROCESS_INFORMATION pi;
    DWORD err = NO_ERROR, n;
    n = GetModuleFileNameW(NULL, exe, ARRAYSIZE(exe));
    if (!n || n >= ARRAYSIZE(exe)) return ERROR_INSUFFICIENT_BUFFER;
    if (FAILED(StringCchPrintfW(cmd, ARRAYSIZE(cmd), L"\"%s\" --agent", exe))) return ERROR_INSUFFICIENT_BUFFER;
    if (!OpenProcessToken(GetCurrentProcess(), TOKEN_DUPLICATE | TOKEN_QUERY, &self)) return GetLastError();
    if (!DuplicateTokenEx(self, MAXIMUM_ALLOWED, NULL, SecurityImpersonation, TokenPrimary, &token)) err = GetLastError();
    CloseHandle(self);
    if (err) return err;
    if (!SetTokenInformation(token, TokenSessionId, &session, sizeof(session))) { err = GetLastError(); CloseHandle(token); return err; }
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.lpDesktop = desktop;
    if (!CreateProcessAsUserW(token, exe, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW | CREATE_SUSPENDED, NULL, NULL, &si, &pi)) err = GetLastError();
    CloseHandle(token);
    if (err) return err;
    if (agentJob) AssignProcessToJobObject(agentJob, pi.hProcess);
    ResumeThread(pi.hThread);
    CloseHandle(pi.hThread);
    agentProcess = pi.hProcess;
    agentSession = session;
    return NO_ERROR;
}

static void WINAPI svc_main(DWORD argc, LPWSTR *argv)
{
    JOBOBJECT_EXTENDED_LIMIT_INFORMATION limit;
    DWORD lastError = 0xFFFFFFFF, fails = 0;
    (void)argc; (void)argv;
    svcHandle = RegisterServiceCtrlHandlerExW(SVC_NAME, svc_ctrl, NULL);
    if (!svcHandle) return;
    svcStop = CreateEventW(NULL, TRUE, FALSE, NULL);
    svcSession = CreateEventW(NULL, FALSE, FALSE, NULL);
    read_params();
    enable_privilege(L"SeTcbPrivilege");
    enable_privilege(L"SeAssignPrimaryTokenPrivilege");
    enable_privilege(L"SeIncreaseQuotaPrivilege");
    agentJob = CreateJobObjectW(NULL, NULL);
    if (agentJob) {
        ZeroMemory(&limit, sizeof(limit));
        limit.BasicLimitInformation.LimitFlags = JOB_OBJECT_LIMIT_KILL_ON_JOB_CLOSE;
        SetInformationJobObject(agentJob, JobObjectExtendedLimitInformation, &limit, sizeof(limit));
    }
    svc_report(SERVICE_RUNNING, NO_ERROR);
    logf_("service started");
    for (;;) {
        HANDLE waits[3];
        DWORD count = 2, session = WTSGetActiveConsoleSessionId(), w;
        if (agentProcess && (WaitForSingleObject(agentProcess, 0) == WAIT_OBJECT_0 || session != agentSession)) {
            logf_("agent of session %lu gone or console session now %lu", agentSession, session);
            agent_kill();
        }
        if (!agentProcess && session != 0xFFFFFFFF) {
            DWORD err = agent_start(session);
            if (err != lastError) { logf_("agent start in session %lu: error %lu", session, err); lastError = err; }
            fails = err ? fails + 1 : 0;
        }
        waits[0] = svcStop; waits[1] = svcSession;
        if (agentProcess) waits[count++] = agentProcess;
        w = WaitForMultipleObjects(count, waits, FALSE, agentProcess ? 30000 : (fails > 5 ? 10000 : 2000));
        if (w == WAIT_OBJECT_0) break;
        if (w == WAIT_OBJECT_0 + 2) Sleep(1000); /* agent ended by itself: do not spin */
    }
    agent_kill();
    if (agentJob) CloseHandle(agentJob);
    logf_("service stopped");
    svc_report(SERVICE_STOPPED, NO_ERROR);
}

int wmain(int argc, WCHAR **argv)
{
    static SERVICE_TABLE_ENTRYW table[] = { { (LPWSTR)SVC_NAME, svc_main }, { NULL, NULL } };
    if (argc > 1 && !wcscmp(argv[1], L"--agent")) return agent_main();
    if (argc > 1 && !wcscmp(argv[1], L"--state")) return state_main();
    if (argc > 1 && !wcscmp(argv[1], L"--self-test")) {
        /* host test of the pure functions: frame and orientation choice */
        static const struct { double w[3]; DWORD frame; int cur, want; } t[] = {
            { { 1, 0, 0 }, 0, -1, DMDO_DEFAULT },   /* cover upright (hinge vertical, top up): gW.x = +1 */
            { { -1, 0, 0 }, 0, -1, DMDO_180 },
            { { 0, -1, 0 }, 0, -1, DMDO_270 },     /* inner native landscape up: cover lies on its side (1.0.8 sign) */
            { { 0, 1, 0 }, 0, -1, DMDO_90 },
            { { 0, -1, 0 }, 1, -1, DMDO_90 },      /* IMU in the cover half: the two landscapes swap */
            { { 0.03, -0.995, -0.37 }, 0, -1, DMDO_270 }, /* 1.0.8: user test sample gC=-0.995,-0.030 (1.0.7 set DMDO_90) */
            { { 1, 0, 0 }, 1, -1, DMDO_DEFAULT },
            { { 1, 0, 0 }, 2, -1, DMDO_180 },
            { { 0.1, 0.1, -0.99 }, 0, DMDO_90, DMDO_90 }, /* flat: keep */
            { { 0.6, -0.5, 0.2 }, 0, DMDO_90, DMDO_90 },  /* near the diagonal: keep */
            { { 0.9, -0.3, 0.2 }, 0, DMDO_90, DMDO_DEFAULT },
        };
        /* 1.0.3: path choice. QDC_ALL_PATHS lists a panel behind every source; the miniport takes source N -> target N only. */
        static const struct { UINT32 src[3], tgt[3]; int n; BOOL other; int want; } p[] = {
            { { 0, 1 }, { 1, 1 }, 2, FALSE, 1 },     /* cover behind source 0 first: take source 1 */
            { { 0, 1 }, { 1, 1 }, 2, TRUE, 0 },      /* the check takes the other pairing */
            { { 0, 1 }, { 0, 0 }, 2, FALSE, 0 },     /* inner: source 0 */
            { { 1 }, { 1 }, 1, TRUE, -1 },           /* no other pairing listed */
            { { 0 }, { 1 }, 1, FALSE, 0 },           /* only a mismatched one: still tried */
            { { 0 }, { 0 }, 0, FALSE, -1 },          /* no candidate */
        };
        int i, bad = 0;
        if (!is_folded_set(2) || !is_folded_set(6) || is_folded_set(3) || is_folded_set(7) || is_folded_set(1) || is_folded_set(5) || is_folded_set(-1)) {
            printf("folded set: unexpected\n"); ++bad;   /* 1.5.2 */
        }
        /* 1.1.0: cover level */
        if (cover_level_for(40, FALSE, 500) != 40 || cover_level_for(40, TRUE, -1) != 40 || cover_level_for(50, TRUE, 0) != 11 ||
                cover_level_for(50, TRUE, 9) != 16 || cover_level_for(50, TRUE, 100) != 66 || cover_level_for(50, TRUE, 300) != 83 ||
                cover_level_for(30, TRUE, 100) != 56 || cover_level_for(50, TRUE, 100000) != 100 || cover_level_for(0, TRUE, 0) != 5) {
            printf("cover level curve: unexpected\n"); ++bad;
        }
        {   /* 1.4.0: smoothing in log10(lux + 1): first sample taken as is, brightening faster than dimming, converges */
            double a = als_smooth(-1, 99, 0), b = als_smooth(0, 99, 1500), c = als_smooth(2, 0, 1500), d = 0;
            int k;
            for (k = 0; k < 30; ++k) d = als_smooth(d, 999, 1000);
            if (fabs(a - 2.0) > 1e-9 || fabs(b - 2.0 * (1.0 - exp(-1.0))) > 1e-9 || fabs(c - (2.0 - 2.0 * (1.0 - exp(-0.375)))) > 1e-9 ||
                    fabs(d - 3.0) > 1e-3 || !is_cover_als_path(L"ACPI#QCOM1A93#2&daba3ff&0#{97f115c8-599a-4153-8894-d2d12899918a}#{4795ECEA-145F-6A96-1234-2eac2a9a1071}") ||
                    is_cover_als_path(L"ACPI#QCOM1A93#2&daba3ff&0#{97f115c8-599a-4153-8894-d2d12899918a}#{2B64EE57-BEA8-44A2-4F91-FE8E66F4CD25}")) {
                printf("cover als smoothing / path: unexpected\n"); ++bad;
            }
        }
        for (i = 0; i < (int)ARRAYSIZE(t); ++i) {
            double c[3];
            int got;
            cover_frame(t[i].w, t[i].frame, c);
            got = orientation_for(c, t[i].cur);
            if (got != t[i].want) { printf("case %d: got %d want %d\n", i, got, t[i].want); ++bad; }
        }
        for (i = 0; i < (int)ARRAYSIZE(p); ++i) {
            int got = pick_candidate(p[i].src, p[i].tgt, p[i].n, p[i].other);
            if (got != p[i].want) { printf("path case %d: got %d want %d\n", i, got, p[i].want); ++bad; }
        }
        /* 1.2.0: external policy */
        if (ext_policy(6, 3, 0) != 1 || ext_policy(7, 3, 0) != 2 || ext_policy(6, 2, 0) != 0 || ext_policy(7, 1, 0) != 0 || ext_policy(6, 0, 0) != 0 ||
                ext_policy(2, 3, 0) != 0 || ext_policy(3, 3, 0) != 0 || ext_policy(4, 3, 0) != 0 || ext_policy(5, 3, 0) != 0 ||
                ext_policy(6, 7, 0) != 3 || ext_policy(7, 7, 0) != 2 || ext_policy(6, 5, 0) != 3 || ext_policy(6, 4, 0) != 0 || ext_policy(7, 6, 0) != 2 ||
                ext_policy(2, 7, 0) != 0 || ext_policy(3, 7, 0) != 0) { /* 1.2.1: bit 2 */
            printf("external policy: unexpected\n"); ++bad;
        }
        /* 1.2.2: the case over the cover. Folded + external: closed -> external only; never without the external; open unfolded unchanged */
        if (ext_policy(6, 7, 1) != 1 || ext_policy(6, 5, 1) != 1 || ext_policy(6, 3, 1) != 1 || ext_policy(6, 6, 1) != 0 ||
                ext_policy(2, 7, 1) != 0 || ext_policy(3, 7, 1) != 0 || ext_policy(7, 7, 1) != 2 || ext_policy(7, 3, 1) != 2) {
            printf("external policy with the case: unexpected\n"); ++bad;
        }
        /* 1.5.3: the fold sensor: folded + cover absent = external only (also with bit 2), open + cover absent = inner + external */
        if (ext_policy_fold(4, 1, 7, 0) != 1 || ext_policy_fold(4, 1, 3, 0) != 1 || ext_policy_fold(4, 1, 2, 0) != 0 || ext_policy_fold(4, 0, 7, 0) != 0 ||
                ext_policy_fold(4, -1, 7, 0) != 0 || ext_policy_fold(5, 0, 7, 0) != 2 || ext_policy_fold(5, -1, 3, 0) != 2 || ext_policy_fold(5, 1, 7, 0) != 0 ||
                ext_policy_fold(5, 0, 1, 0) != 0 || ext_policy_fold(6, 1, 7, 0) != 3 || ext_policy_fold(6, 1, 7, 1) != 1 || ext_policy_fold(7, 0, 7, 1) != 2 ||
                ext_policy_fold(2, 1, 7, 1) != 0 || ext_policy_fold(3, 0, 7, 0) != 0) {
            printf("external policy with the fold sensor: unexpected\n"); ++bad;
        }
        {   /* 1.2.2: debounce (600 ms): a 300 ms flap changes nothing, a steady change does, -1 counts as open */
            static const struct { int raw; ULONGLONG t; int change, state; } s[] = {
                { 1, 0, 0, 0 }, { 1, 300, 0, 0 }, { 0, 400, 0, 0 }, { 0, 1000, 0, 0 },   /* closed 400 ms only: no change */
                { 1, 2000, 0, 0 }, { 1, 2500, 0, 0 }, { 1, 2600, 1, 1 }, { 1, 3000, 0, 1 }, /* closed 600 ms: CLOSED once */
                { 0, 4000, 0, 1 }, { 1, 4200, 0, 1 }, { -1, 5000, 0, 1 }, { -1, 5500, 0, 1 }, { -1, 5600, 1, 0 }, /* -1 = open */
            };
            int st = 0, cand = 0, k;
            ULONGLONG since = 0;
            for (k = 0; k < (int)ARRAYSIZE(s); ++k) {
                int ch = case_debounce(s[k].raw, s[k].t, &st, &cand, &since);
                if (ch != s[k].change || st != s[k].state) { printf("case debounce step %d: change %d state %d\n", k, ch, st); ++bad; }
            }
        }
        printf("self-test %s (%d cases)\n", bad ? "FAILED" : "ok", (int)(ARRAYSIZE(t) + ARRAYSIZE(p) + 6));
        return bad ? 1 : 0;
    }
    if (!StartServiceCtrlDispatcherW(table)) {
        printf("q2qfold: Win32 service Q2qFold; --agent, --state and --self-test are the other modes (error %lu)\n", GetLastError());
        return 1;
    }
    return 0;
}
