/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_flow 0.4.0 (2026-12-16): multi-chunk identify_init + validated atomic template storage + resting-finger arm guard.
 *   - Samsung HAL (FPBAuthService::identify) sends concatenated templates up to 4 * 0x96000 bytes (0x258000 B) in 0x96000-byte
 *     chunks via TA_IDENTIFY_INIT with Req+4 = chunk index (0..3), ending on the first chunk < 0x96000 (or an explicit 0-byte
 *     chunk when total is an exact multiple of 0x96000). Earlier versions truncated at 0x96000, corrupting multi-finger identify
 *     once 2+ updated templates exceeded 614,400 bytes.
 *   - Every template read/write validates Samsung's 12-byte header size (be32[0]+0x74 == len || be32[2]+0x0a == len), writes
 *     atomically via .new with readback verification, preserves the previous valid file as .prev, and auto-recovers from .prev
 *     if the primary file is ever damaged.
 *   - If identify_do completes an immediate capture inside FlowArm (finger still resting after unlock), any valid template update
 *     is persisted and identify is re-armed instead of falling through to FdtOnly ("nothing enrolled").
 * q2qfp_flow 0.2.3 (2026-12-09): TA bio index 1..4 (fpg9: index 0 -> 0x33 at 100 %, no template).
 * q2qfp_flow 0.3.9 (2026-12-13, dst1: Stop-Service WbioSrvc with the lock-screen identify pending stayed in STOP_PENDING > 40 s
 *   and the adapter received no cancel at all: WinBio waits for the pending capture before it cancels anything). FlowStopping():
 *   abort flag OR the WbioSrvc service itself in STOP_PENDING (QueryServiceStatus, at most every 250 ms). The capture wait in
 *   SensorFinishCapture and the silent waits here poll it, cancel their own I/O and return WINBIO_E_CANCELED. WinBio may also
 *   wait on the capture's OVERLAPPED itself (no adapter code running): a watcher thread (own DLL reference) polls the same
 *   state every 250 ms and cancels the pending sensor I/O (CancelIoEx) once the service is stopping.
 * q2qfp_flow 0.3.8 (2026-12-13, dsv1: a WbioSrvc restart with an identify pending hung the test hook): no wait inside a WinBio
 *   callback outlives a cancel, a detach or a service stop. FlowAbort() (no lock) ends any silent wait at once and is called
 *   first by every teardown callback; each wait polls the abort flag every 15 ms. The silent identify wait has no limit of
 *   its own (re-armed every 60 s without a touch, never reported as an error); the enrollment 0x27 retry stays at 8 s.
 * q2qfp_flow 0.3.7 (2026-12-13, user test with 0.3.6: finger 1 unlocks, finger 2 enrolled at index 2 never matches; lock
 *   screen shows 'could not scan' before any touch):
 *   - identify passes ALL stored templates, concatenated in index order as the Android HAL does (FPBAuthServiceStorage::
 *     readAllTemplates reads every template file into one buffer; BAuth_Identify_Init copies that buffer to +0x10c with the
 *     total length at +0x9610c). A match is status 0 AND a matched index (+0x14) that is one of the indexes passed;
 *   - an identify capture the TA cannot use (0x27, or status 0 without a matched index: the IRQ line was already high when
 *     the capture was armed) is not reported: re-arm and wait silently for a real lift + touch; a WinBio cancel ends the wait.
 * q2qfp_flow 0.3.6 (2026-12-13, user enrollments 13:16/13:16:35): Windows Hello ends an enrollment after about SampleHint + 1
 *   captures (21 with a hint of 20, both attempts), and about half of the captures were the TA's 0x27 ('capture not usable',
 *   the finger still resting after an accepted sample), so the TA stopped at 95 % (18 samples). Now a 0x27 is absorbed inside
 *   the same WinBio capture (re-arm, wait for the finger to lift and touch again, up to 3 times / 8 s) and the hint is 40.
 * q2qfp_flow 0.3.5 (2026-12-13, hel2 adapter.log): the Gatekeeper handle saved in an earlier boot no longer verifies
 *   (skeymast: 'GetSecureFailureRecord failed', 'Not found record entry', GK verify -506 -> no HAT -> enrollment refused after
 *   the first, identify-only touch). As q2q_fptest does, a failed verify re-enrolls the adapter's own Gatekeeper password in
 *   this boot and verifies once more.
 * q2qfp_flow 0.3.4 (2026-12-13, hel2): a cancel during an enrollment (WinBio cancels and restarts captures) leaves the TA
 *   without an armed enroll session; the next arm sends enroll_init again (the TA keeps the progress, as in the re-arm).
 * q2qfp_flow 0.3.3 (2026-12-13, dsi1b): type_check asked again before the first capture when the attach one answered 0.
 * q2qfp_flow 0.3.2 (2026-12-13, dsi1): the secure start-up never runs inside the WinBio service. In dsi1 the start-up run from
 * the sensor Attach (keymaster64 0x200/0x207/0x20d, then 0x215) ended every time in a fail-fast of wbiosrvc.dll (0xC0000409 /
 * 7, 0.7 s after attach; 26 service restarts), while the same code in q2q_fptest cached credential 11 at once. It now runs at
 * boot in its own process (task \q2q\FpSecure: q2q_fptest secure); the adapter only reads the volatile marker SecureReady
 * (no TrustZone call) and, before an enroll/identify, waits up to 20 s for it.
 * q2qfp_flow 0.3.0 (2026-12-12): secure start-up (q2qfp_secure.c) once per boot before the first TA session.
 * q2qfp_flow 0.2.0 (2026-12-08): the Android HAL session around enroll and identify is now reproduced (see below).
 * q2qfp_flow 0.1.0 (2026-12-07): TA command sequence behind the WinBio adapters, modelled on the Android HAL loop
 * (libbauthserver check_opcode, observed in the binary): every *_do call returns an opcode telling the host what to do
 * next. Known so far (TA securefp, gf_set_check_finger_down): 4 = finger detection armed, wait for the sensor interrupt.
 * Handled here: 4 (wait: return to the framework, which waits on the WBDI driver), 8 and 0x2a (hardware reset through
 * the driver), anything else = call *_do again (bounded). As in the HAL, the returned opcode is passed back as the
 * parameter of the next *_do (word 2 of the request; 1 on the first call after *_init). The response words are logged in full so that the layout
 * guesses below can be checked against a real session:
 *   enroll_do  rsp: [0] opcode, [4] status, [0x10] percentage, [0x14] enrolled count, [0x18] total count,
 *              [0x1c..] template data, length @0xa0020;
 *   identify_do rsp: [0] opcode, [4] status (0 identified, 0x20 no match, 0x27 bad capture), [0x10] score, [0x14] matched
 *              biometric index (2026-12-12, RE of the HAL; see FlowIdentify).
 * State kept outside TrustZone in C:\ProgramData\q2qfp: meta.bin (TA metadata from prepare / enroll_final), map.bin
 * (TA index -> Windows identity), templ-<index>.bin, gk_handle.bin (Gatekeeper password handle), adapter.log.
 *
 * 0.2.0 (2026-12-08, from the TA's handlers and the fptest runs fpk2/fpr2-fpr4):
 *  - before every enroll and identify: the session key chain skeymast 0x203 -> authhat -> securefp cmd 15 (q2qfp_key.c);
 *  - before enroll_init: a hardware auth token. The control command 12 with BAUTH op 0x2b (pre-enroll) gives the challenge, Gatekeeper
 *    in skeymast verifies the adapter's own password with it (q2qfp_gk.c, own uid, handle kept in gk_handle.bin), and
 *    hat_op (cmd 13, 0x480/0x440, HAT at +4) hands the token to securefp;
 *  - enroll_init / identify_init in the HAL layout: user id at +0xc, index +0x10c, 7 at +0x110 and store path at +0x114
 *    (enroll, 0x180 bytes); user id at +0xc, template at +0x10c with its length at +0x9610c and store path at +0x96559
 *    (identify, 0x965c0 bytes);
 *  - the enrolled template comes from the op-0 response at 100 % (data at +0x1c, length at +0x9601c); identify_do gives
 *    the result at +0x10 / +0x14 and an updated template at +0x38 (length at +0x96038);
 *  - identify never runs without a session key AND a stored template (the TA dies on identify_do otherwise, user tests 3
 *    and fpk1): with no template, or if the key chain fails, a touch is detected through enroll and reported as no match.
 */
#define NTDDI_VERSION 0x0A000000
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#include <winbio_types.h>
#include <winbio_err.h>
#include <stdio.h>
#include <stdarg.h>
#include "q2qfp_ta.h"
#include "q2qfp_flow.h"
#include "q2qfp_secure.h"
#include "q2qfp_key.h"
#include "q2qfp_gk.h"
#include "../q2qfp/q2qfp_ioctl.h"

#define DIR L"C:\\ProgramData\\q2qfp"
#define OP_WAIT_IRQ 4
#define MAX_FINGERS 10
#define TA_MAX_FINGERS 4      /* securefp keeps bio indexes 1..4 */
#define USERID "0"
#define STOREPATH "/data/vendor/biometrics/fp/User_0"
#define TEMPL_CHUNK_MAX 0x96000U
#define TEMPL_MAX_CHUNKS 4U
#define TEMPL_SINGLE_MAX TEMPL_CHUNK_MAX
#define TEMPL_ALL_MAX (TEMPL_CHUNK_MAX * TEMPL_MAX_CHUNKS)

typedef struct { LONG Index; ULONG SubFactor; WINBIO_IDENTITY Identity; } MAP_ENTRY;

static CRITICAL_SECTION Lock;
static Q2QFP_TA Ta;
static BOOL Open, Prepared;
static HANDLE Device;
static LONG Attached;
static BOOL EnrollActive, EnrollInitDone, EnrollCancelled;
static ULONG EnrollPercent, EnrollIndex;
static BYTE *Rsp;           /* 0xa0100 bytes */
static BYTE *Req;           /* 0x96780 bytes */
static BYTE *AllTempl;      /* 0.4.0: 4 * 0x96000 = 0x258000 bytes (multi-chunk identify_init) */
static BYTE *VerifyBuf;     /* 0.4.0: 0x96000 bytes for WriteTemplate readback verification */
static LONG LastMatch = -1;
static LONG IdentifyIndex = -1;   /* first template passed to identify_init, -1 = none (touch detection only) */
static LONG IdentifySet[TA_MAX_FINGERS + 1];   /* 0.3.7: IdentifySet[i] = 1 when index i was passed */
static volatile LONG CancelReq;   /* 0.3.7: set by FlowCancel without the lock, ends WaitRetouch */
static BOOL FdtOnly;          /* identify with nothing enrolled: finger detection armed through enroll (2026-12-07 fpt1) */
static ULONG SensorType;      /* type_check result (6 on this phone): picks the authhat encapsulation target */
static ULONG NextOp = 1;      /* bauth continuation: the opcode the TA returned is passed back in the next *_do (HAL: BAuth_*_Do(&op)) */

VOID FlowLog(const char *fmt, ...)
{
    char line[1024];
    SYSTEMTIME t;
    va_list a;
    HANDLE f;
    int n;
    DWORD w;
    GetLocalTime(&t);
    n = _snprintf_s(line, sizeof(line), _TRUNCATE, "%04u-%02u-%02u %02u:%02u:%02u.%03u [%lu] ", t.wYear, t.wMonth, t.wDay, t.wHour, t.wMinute, t.wSecond,
                    t.wMilliseconds, GetCurrentThreadId());
    va_start(a, fmt);
    n += _vsnprintf_s(line + n, sizeof(line) - n, _TRUNCATE, fmt, a);
    va_end(a);
    if (n < 0 || n > (int)sizeof(line) - 3) n = (int)sizeof(line) - 3;
    line[n++] = '\r'; line[n++] = '\n';
    f = CreateFileW(DIR L"\\adapter.log", FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, 0, NULL);
    if (f != INVALID_HANDLE_VALUE) { WriteFile(f, line, n, &w, NULL); CloseHandle(f); }
}

static VOID LogWords(const char *tag, const BYTE *p, DWORD n)
{
    char s[600];
    int k = 0;
    DWORD i;
    for (i = 0; i + 4 <= n && k < (int)sizeof(s) - 12; i += 4) k += _snprintf_s(s + k, sizeof(s) - k, _TRUNCATE, " %08lx", *(const ULONG *)(p + i));
    s[k] = 0;
    FlowLog("%s:%s", tag, s);
}

static BOOL ReadAll(const WCHAR *name, BYTE *buf, DWORD max, DWORD *len)
{
    WCHAR path[MAX_PATH];
    HANDLE f;
    BOOL ok;
    _snwprintf_s(path, MAX_PATH, _TRUNCATE, L"%s\\%s", DIR, name);
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) { *len = 0; return FALSE; }
    ok = ReadFile(f, buf, max, len, NULL);
    CloseHandle(f);
    return ok;
}

static BOOL WriteAll(const WCHAR *name, const BYTE *buf, DWORD len)
{
    WCHAR path[MAX_PATH], tmp[MAX_PATH];
    HANDLE f;
    DWORD w = 0;
    BOOL ok;
    _snwprintf_s(path, MAX_PATH, _TRUNCATE, L"%s\\%s", DIR, name);
    _snwprintf_s(tmp, MAX_PATH, _TRUNCATE, L"%s\\%s.new", DIR, name);
    f = CreateFileW(tmp, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    ok = WriteFile(f, buf, len, &w, NULL) && w == len && FlushFileBuffers(f);
    CloseHandle(f);
    return ok && MoveFileExW(tmp, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH);
}

static ULONG ReadBe32(const BYTE *p)
{
    return ((ULONG)p[0] << 24) | ((ULONG)p[1] << 16) | ((ULONG)p[2] << 8) | (ULONG)p[3];
}

/* 0.4.0: Samsung FPBAuthServiceStorage::isValidTemplFormat */
static BOOL IsValidTemplate(const BYTE *buf, DWORD len)
{
    ULONG h0, h8;
    if (!buf || len < 12 || len > TEMPL_SINGLE_MAX) return FALSE;
    h0 = ReadBe32(buf);
    h8 = ReadBe32(buf + 8);
    return (h0 + 0x74U == len) || (h8 + 0x0aU == len);
}

/* Read an entire file without silent truncation; returns FALSE if size > max or read fails */
static BOOL ReadExactFile(const WCHAR *name, BYTE *buf, DWORD max, DWORD *len)
{
    WCHAR path[MAX_PATH];
    HANDLE f;
    LARGE_INTEGER sz;
    DWORD got = 0;
    BOOL ok;
    *len = 0;
    _snwprintf_s(path, MAX_PATH, _TRUNCATE, L"%s\\%s", DIR, name);
    f = CreateFileW(path, GENERIC_READ, FILE_SHARE_READ, NULL, OPEN_EXISTING, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) return FALSE;
    if (!GetFileSizeEx(f, &sz) || sz.QuadPart <= 0 || sz.QuadPart > (LONGLONG)max) {
        FlowLog("template file %ls invalid size %lld (max %lu)", name, sz.QuadPart, max);
        CloseHandle(f);
        return FALSE;
    }
    ok = ReadFile(f, buf, (DWORD)sz.QuadPart, &got, NULL) && got == (DWORD)sz.QuadPart;
    CloseHandle(f);
    if (!ok) return FALSE;
    *len = got;
    return TRUE;
}

/* Atomic validated template save: verify header before write, write .new + flush + full readback verify, keep old valid as .prev */
static BOOL WriteTemplate(ULONG idx, const BYTE *buf, DWORD len)
{
    WCHAR name[32], prevName[40], tmpName[40], path[MAX_PATH], prevPath[MAX_PATH], tmpPath[MAX_PATH];
    HANDLE f;
    DWORD w = 0, got = 0, oldLen = 0;
    BOOL ok;
    if (!IsValidTemplate(buf, len)) {
        FlowLog("template %lu rejected before write: invalid header/length (%lu B)", idx, len);
        return FALSE;
    }
    _snwprintf_s(name, 32, _TRUNCATE, L"templ-%lu.bin", idx);
    _snwprintf_s(prevName, 40, _TRUNCATE, L"templ-%lu.bin.prev", idx);
    _snwprintf_s(tmpName, 40, _TRUNCATE, L"templ-%lu.bin.new", idx);
    _snwprintf_s(path, MAX_PATH, _TRUNCATE, L"%s\\%s", DIR, name);
    _snwprintf_s(prevPath, MAX_PATH, _TRUNCATE, L"%s\\%s", DIR, prevName);
    _snwprintf_s(tmpPath, MAX_PATH, _TRUNCATE, L"%s\\%s", DIR, tmpName);
    f = CreateFileW(tmpPath, GENERIC_WRITE, 0, NULL, CREATE_ALWAYS, 0, NULL);
    if (f == INVALID_HANDLE_VALUE) {
        FlowLog("template %lu write open failed err %lu", idx, GetLastError());
        return FALSE;
    }
    ok = WriteFile(f, buf, len, &w, NULL) && w == len && FlushFileBuffers(f);
    CloseHandle(f);
    if (!ok) {
        DeleteFileW(tmpPath);
        FlowLog("template %lu write/flush failed (%lu/%lu B)", idx, w, len);
        return FALSE;
    }
    if (!VerifyBuf || !ReadExactFile(tmpName, VerifyBuf, TEMPL_SINGLE_MAX, &got) || got != len || memcmp(VerifyBuf, buf, len) != 0) {
        DeleteFileW(tmpPath);
        FlowLog("template %lu readback verify failed (got %lu want %lu): keeping previous", idx, got, len);
        return FALSE;
    }
    /* Backup current valid template to .prev before atomic swap */
    if (ReadExactFile(name, VerifyBuf, TEMPL_SINGLE_MAX, &oldLen) && IsValidTemplate(VerifyBuf, oldLen)) {
        WriteAll(prevName, VerifyBuf, oldLen);
    }
    if (!MoveFileExW(tmpPath, path, MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        DeleteFileW(tmpPath);
        FlowLog("template %lu atomic rename failed err %lu", idx, GetLastError());
        return FALSE;
    }
    FlowLog("template %lu saved atomically (%lu B, verified; prev %lu B)", idx, len, oldLen);
    return TRUE;
}

/* Read & validate a template, automatically recovering from .prev if the primary file is missing or invalid */
static BOOL ReadTemplate(LONG idx, BYTE *dst, DWORD maxLen, DWORD *outLen)
{
    WCHAR name[32], prevName[40];
    DWORD got = 0;
    *outLen = 0;
    _snwprintf_s(name, 32, _TRUNCATE, L"templ-%ld.bin", idx);
    _snwprintf_s(prevName, 40, _TRUNCATE, L"templ-%ld.bin.prev", idx);
    if (ReadExactFile(name, dst, maxLen, &got) && IsValidTemplate(dst, got)) {
        *outLen = got;
        return TRUE;
    }
    if (got) FlowLog("template %ld primary invalid (%lu B): checking .prev backup", idx, got);
    if (ReadExactFile(prevName, dst, maxLen, &got) && IsValidTemplate(dst, got)) {
        FlowLog("template %ld recovered from .prev (%lu B)", idx, got);
        WriteAll(name, dst, got);
        *outLen = got;
        return TRUE;
    }
    return FALSE;
}

VOID FlowInit(VOID)
{
    InitializeCriticalSection(&Lock);
    CreateDirectoryW(DIR, NULL);
}

/* one TA call; the request buffer already holds the parameters, cmd goes to word 0 */
static DWORD Call(const char *tag, ULONG cmd, DWORD reqLen, DWORD rspLen)
{
    DWORD e;
    ULONGLONG t0 = GetTickCount64();
    *(ULONG *)Req = cmd;
    ZeroMemory(Rsp, rspLen);
    e = TaSend(&Ta, Req, reqLen, Rsp, rspLen);
    FlowLog("%s cmd %lu err %lu written %llu ms %llu", tag, cmd, e, Ta.LastWritten, GetTickCount64() - t0);
    LogWords(tag, Rsp, rspLen < 0x40 ? rspLen : 0x40);
    return e;
}

/* gpio38 level through the driver (Q2QFP_IOCTL_STATE): 1 high, 0 low, -1 unknown */
static LONG IrqLevel(VOID)
{
    Q2QFP_STATE st;
    DWORD got = 0;
    OVERLAPPED ov;
    LONG r = -1;
    if (!Device) return -1;
    ZeroMemory(&ov, sizeof(ov));
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent) return -1;
    ZeroMemory(&st, sizeof(st));
    if (DeviceIoControl(Device, Q2QFP_IOCTL_STATE, NULL, 0, &st, sizeof(st), &got, &ov) ||
        (GetLastError() == ERROR_IO_PENDING && GetOverlappedResult(Device, &ov, &got, TRUE)))
        r = got >= sizeof(st) && st.Irq <= 1 ? (LONG)st.Irq : -1;
    CloseHandle(ov.hEvent);
    return r;
}

/* after a 0x27 re-arm: wait until the finger is lifted (gpio38 low once) and put down again (high), within ms */
static BOOL WaitRetouch(DWORD ms)
{
    ULONGLONG end = GetTickCount64() + ms;
    BOOL lifted = FALSE;
    while (GetTickCount64() < end) {
        LONG l = IrqLevel();
        if (l < 0) return FALSE;
        if (FlowStopping()) return FALSE;
        if (!l) lifted = TRUE;
        else if (lifted) return TRUE;
        Sleep(15);
    }
    return FALSE;
}

static VOID DeviceIoctl(ULONG code, ULONG in)
{
    DWORD got = 0;
    OVERLAPPED ov;
    ZeroMemory(&ov, sizeof(ov));
    ov.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!ov.hEvent || !Device) return;
    if (!DeviceIoControl(Device, code, &in, sizeof(in), NULL, 0, &got, &ov) && GetLastError() == ERROR_IO_PENDING) GetOverlappedResult(Device, &ov, &got, TRUE);
    CloseHandle(ov.hEvent);
}

static HRESULT Prepare(VOID)
{
    DWORD len = 0, e, outLen;
    ZeroMemory(Req, 0xa040);
    if (ReadAll(L"meta.bin", Req + 0xc, 0xa000, &len) && len) {
        *(ULONG *)(Req + 8) = 1;
        *(ULONG *)(Req + 0xa00c) = len;
    } else {
        *(ULONG *)(Req + 8) = 2;
    }
    FlowLog("prepare param %lu meta %lu", *(ULONG *)(Req + 8), len);
    e = Call("prepare", TA_PREPARE, 0xa040, 0xa040);
    if (e) return HRESULT_FROM_WIN32(e);
    outLen = *(ULONG *)(Rsp + 0xa00c);
    FlowLog("prepare out len %lu status 0x%lx", outLen, *(ULONG *)(Rsp + 4));
    if (outLen && outLen <= 0xa000) WriteAll(L"meta.bin", Rsp + 0xc, outLen);
    return S_OK;
}

/* 0.3.9: stop watcher, one per process: cancels the pending sensor I/O when the service is stopping */
static LONG WatcherStarted;
static DWORD WINAPI StopWatcher(LPVOID mod)
{
    for (;;) {
        Sleep(250);
        if (FlowStopping()) {
            HANDLE d = Device;
            FlowLog("stop watcher: service stopping or cancel: pending sensor I/O cancelled (%p)", d);
            if (d) CancelIoEx(d, NULL);
            break;
        }
    }
    InterlockedExchange(&WatcherStarted, 0);
    FreeLibraryAndExitThread((HMODULE)mod, 0);
}

static VOID StartStopWatcher(VOID)
{
    HMODULE self = NULL;
    HANDLE t;
    if (InterlockedExchange(&WatcherStarted, 1)) return;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS, (LPCWSTR)(void *)StopWatcher, &self)) { InterlockedExchange(&WatcherStarted, 0); return; }
    t = CreateThread(NULL, 0, StopWatcher, self, 0, NULL);
    if (t) CloseHandle(t); else { FreeLibrary(self); InterlockedExchange(&WatcherStarted, 0); }
}

HRESULT FlowAttach(HANDLE device)
{
    HRESULT hr = S_OK;
    EnterCriticalSection(&Lock);
    Device = device;
    Attached++;
    StartStopWatcher();
    if (!Rsp) Rsp = (BYTE *)VirtualAlloc(NULL, 0xa0100, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!Req) Req = (BYTE *)VirtualAlloc(NULL, 0x96780, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!AllTempl) AllTempl = (BYTE *)VirtualAlloc(NULL, TEMPL_ALL_MAX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!VerifyBuf) VerifyBuf = (BYTE *)VirtualAlloc(NULL, TEMPL_SINGLE_MAX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!Rsp || !Req || !AllTempl || !VerifyBuf) { hr = E_OUTOFMEMORY; goto out; }
    if (!Open) {
        DWORD e = TaOpen(&Ta);
        FlowLog("ta open err %lu if %lu ver %lu.%lu", e, Ta.InterfaceVersion, Ta.Major, Ta.Minor);
        if (e) { hr = HRESULT_FROM_WIN32(e); goto out; }
        Open = TRUE;
        /* 2026-12-12: keymaster64 start-up + HwVault credentials 0/1/11 from the K250A, once per boot, before any securefp
         * session (securefp derives its template key through HwVault slot 11; without it enroll ends with 0x48). Needs q2qspss
         * (SPU, SPL listener, DMA buffer) and q2qese; a failure is logged and the flow goes on (the TA then reports it). */
        FlowLog("secure start-up at attach: %s (done by the boot task \\q2q\\FpSecure, not in this service)", SecureReady() ? "ready" : "not yet");
        {
            ULONG st = 0, res = 0;
            e = TaTypeCheck(&Ta, 7, &st, &res);
            FlowLog("type_check err %lu status 0x%lx result 0x%lx", e, st, res);
            SensorType = res;
        }
    }
    if (!Prepared) {
        hr = Prepare();
        Prepared = SUCCEEDED(hr);
    }
out:
    LeaveCriticalSection(&Lock);
    return hr;
}

VOID FlowDetach(VOID)
{
    EnterCriticalSection(&Lock);
    if (--Attached <= 0) {
        Attached = 0;
        Device = NULL;
    }
    LeaveCriticalSection(&Lock);
}

BOOL FlowReady(VOID) { return Open && Prepared; }

/* session key (and, for enroll, the auth token) as BAuth_GetK_From_KM + BAuth_Hat_OP do before the TA commands */
static HRESULT Session(BOOL hat)
{
    static BYTE handle[256], token[128];
    DWORD hlen = 0, tlen, r;
    ULONGLONG chal = 0;
    {
        DWORD i;
        for (i = 0; i < 40 && !SecureReady(); i++) Sleep(500);
        FlowLog("session: secure start-up %s", SecureReady() ? "ready (credential 11 cached in this boot)" : "NOT ready after 20 s (boot task \\q2q\\FpSecure)");
    }
    if (!SensorType) {
        /* 2026-12-13 dsi1b: the type_check at the first attach of the boot answered 0 (12-07 and the q2q_fptest runs: 6; 0 = no
         * sensor answer, as with LDO16 off): ask again before the first capture */
        DWORD i, e;
        ULONG st = 0, res = 0;
        for (i = 0; i < 5 && !res; i++) {
            if (i) Sleep(200);
            e = TaTypeCheck(&Ta, 7, &st, &res);
            FlowLog("session: type_check again err %lu status 0x%lx result 0x%lx", e, st, res);
        }
        if (res) SensorType = res;
    }
    r = FpKeyChain(&Ta, SensorType, FlowLog);
    FlowLog("session: key chain %lu", r);
    if (r) return WINBIO_E_DEVICE_FAILURE;
    if (!hat) return S_OK;
    if (!ReadAll(L"gk_handle.bin", handle, sizeof(handle), &hlen) || hlen < 32) {
        hlen = sizeof(handle);
        r = GkEnroll(NULL, 0, handle, &hlen, FlowLog);
        FlowLog("session: gatekeeper enroll %lu handle %lu", r, hlen);
        if (r || !hlen) return WINBIO_E_DEVICE_FAILURE;
        WriteAll(L"gk_handle.bin", handle, hlen);
    }
    r = FpPreEnroll(&Ta, &chal, FlowLog);     /* hat_op checks the pre-enroll challenge (control op 0x2b), not cmd 19 */
    if (r || !chal) { FlowLog("session: challenge failed %lu", r); return WINBIO_E_DEVICE_FAILURE; }
    tlen = sizeof(token);
    r = GkVerify(chal, handle, hlen, NULL, 0, token, &tlen, FlowLog);
    FlowLog("session: gatekeeper verify %lu token %lu", r, tlen);
    if (r || tlen != 0x45) {
        /* the saved handle belongs to an earlier boot: its failure record is not in skeymast's memory and Windows has no
         * persistent Gatekeeper storage. Enroll the adapter's own password again (as q2q_fptest MintHat) and verify once. */
        hlen = sizeof(handle);
        r = GkEnroll(NULL, 0, handle, &hlen, FlowLog);
        FlowLog("session: gatekeeper re-enroll %lu handle %lu", r, hlen);
        if (r || !hlen) return WINBIO_E_DEVICE_FAILURE;
        WriteAll(L"gk_handle.bin", handle, hlen);
        r = FpPreEnroll(&Ta, &chal, FlowLog);
        if (r || !chal) { FlowLog("session: challenge failed %lu", r); return WINBIO_E_DEVICE_FAILURE; }
        tlen = sizeof(token);
        r = GkVerify(chal, handle, hlen, NULL, 0, token, &tlen, FlowLog);
        FlowLog("session: gatekeeper verify (new handle) %lu token %lu", r, tlen);
        if (r || tlen != 0x45) return WINBIO_E_DEVICE_FAILURE;
    }
    r = FpHatOp(&Ta, token, tlen, FlowLog);
    FlowLog("session: hat_op %lu", r);
    SecureZeroMemory(token, sizeof(token));
    return r ? WINBIO_E_DEVICE_FAILURE : S_OK;
}

static DWORD EnrollInit(const char *tag, ULONG index)
{
    ZeroMemory(Req, 0x180);
    *(ULONG *)(Req + 8) = 1;
    memcpy(Req + 0xc, USERID, sizeof(USERID) - 1);
    *(ULONG *)(Req + 0x10c) = index;
    *(ULONG *)(Req + 0x110) = 7;
    memcpy(Req + 0x114, STOREPATH, sizeof(STOREPATH) - 1);
    return Call(tag, TA_ENROLL_INIT, 0x180, 0x40);
}

/* 0.4.0: load every valid mapped template into AllTempl (up to 4 * 0x96000 B, never truncating) */
static LONG LoadAllTemplates(DWORD *len)
{
    MAP_ENTRY m[MAX_FINGERS];
    DWORD n = 0, i, total = 0;
    LONG first = -1, idx;
    ZeroMemory((void *)IdentifySet, sizeof(IdentifySet));
    *len = 0;
    if (!AllTempl) return -1;
    ReadAll(L"map.bin", (BYTE *)m, sizeof(m), &n);
    for (idx = 1; idx <= TA_MAX_FINGERS; idx++) {
        for (i = 0; i < n / sizeof(MAP_ENTRY) && m[i].Index != idx; i++) { }
        if (i == n / sizeof(MAP_ENTRY)) continue;
        {
            DWORD got = 0, avail = TEMPL_ALL_MAX - total;
            if (avail > TEMPL_SINGLE_MAX) avail = TEMPL_SINGLE_MAX;
            if (ReadTemplate(idx, AllTempl + total, avail, &got) && got) {
                total += got;
                IdentifySet[idx] = 1;
                if (first < 0) first = idx;
                FlowLog("identify: template %ld (%lu B, valid) at +%lu (total %lu)", idx, got, total - got, total);
            } else {
                FlowLog("identify: template %ld skipped (missing or invalid)", idx);
            }
        }
    }
    *len = total;
    return first;
}

/* 0.4.0: send AllTempl[0..total) via TA_IDENTIFY_INIT in 0x96000-byte chunks (FPBAuthService::identify loop) */
static DWORD SendIdentifyInit(const char *tag, DWORD total)
{
    ULONG chunk;
    DWORD e = 0;
    for (chunk = 0; chunk < TEMPL_MAX_CHUNKS; chunk++) {
        DWORD off = chunk * TEMPL_CHUNK_MAX;
        DWORD rem = total > off ? total - off : 0;
        DWORD clen = rem > TEMPL_CHUNK_MAX ? TEMPL_CHUNK_MAX : rem;
        char ctag[48];
        ZeroMemory(Req, 0x965c0);
        *(ULONG *)(Req + 4) = chunk;
        *(ULONG *)(Req + 8) = 1;
        memcpy(Req + 0xc, USERID, sizeof(USERID) - 1);
        if (clen) memcpy(Req + 0x10c, AllTempl + off, clen);
        *(ULONG *)(Req + 0x9610c) = clen;
        memcpy(Req + 0x96559, STOREPATH, sizeof(STOREPATH) - 1);
        _snprintf_s(ctag, sizeof(ctag), _TRUNCATE, "%s[%lu/%luB]", tag, chunk, clen);
        e = Call(ctag, TA_IDENTIFY_INIT, 0x965c0, 0x1c0);
        if (e) return e;
        if (*(ULONG *)(Rsp + 4) != 0) {
            FlowLog("%s: TA status 0x%lx at chunk %lu", tag, *(ULONG *)(Rsp + 4), chunk);
            return ERROR_GEN_FAILURE;
        }
        if (clen < TEMPL_CHUNK_MAX) break;
    }
    return 0;
}

/* call *_do until the TA asks for the interrupt (or gives up); returns the last opcode in *op */
static HRESULT DoLoop(BOOL enroll, ULONG *op, BOOL *sawCapture)
{
    ULONG k;
    if (sawCapture) *sawCapture = FALSE;
    for (k = 0; k < 40; k++) {
        DWORD e;
        ZeroMemory(Req, 0x40);
        *(ULONG *)(Req + 8) = NextOp;
        e = Call(enroll ? "enroll_do" : "identify_do", enroll ? TA_ENROLL_DO : TA_IDENTIFY_DO, 0x40, enroll ? 0xa0040 : 0xa00c0);
        if (e) return HRESULT_FROM_WIN32(e);
        *op = *(ULONG *)Rsp;
        NextOp = *op ? *op : 1;
        if (enroll) {
            /* fpt1 (user touching): enroll_do 1 -> op 4 (finger detection armed), after the gpio38 interrupt enroll_do 4 -> op 5 ->
             * op 6 -> op 0 with words {0x10: 5, 0x14: 1, 0x18: 1}; the intermediate responses are all zero, so the progress
             * word (0x10, 5 % after one touch) is only read from the op 0 response that closes a sample */
            if (*op == 0) EnrollPercent = *(ULONG *)(Rsp + 0x10);
            FlowLog("enroll op %lu status 0x%lx percent %lu count %lu/%lu tlen %lu", *op, *(ULONG *)(Rsp + 4), EnrollPercent,
                    *(ULONG *)(Rsp + 0x14), *(ULONG *)(Rsp + 0x18), *(ULONG *)(Rsp + 0x9601c));
            if (EnrollPercent >= 100) {
                DWORD tl = *(ULONG *)(Rsp + 0x9601c);
                if (*(ULONG *)(Rsp + 4)) FlowLog("enroll: 100 %% with status 0x%lx (no template)", *(ULONG *)(Rsp + 4));
                if (tl && tl <= TEMPL_SINGLE_MAX) {
                    WriteTemplate(EnrollIndex, Rsp + 0x1c, tl);
                }
                return S_OK;
            }
        } else {
            if (*op == 5 || *op == 6) { if (sawCapture) *sawCapture = TRUE; }
            FlowLog("identify op %lu status 0x%lx w10 %lu w14 %ld upd %lu", *op, *(ULONG *)(Rsp + 4), *(ULONG *)(Rsp + 0x10), *(LONG *)(Rsp + 0x14),
                    *(ULONG *)(Rsp + 0x96038));
        }
        if (*op == OP_WAIT_IRQ) return S_OK;
        if (*op == 8 || *op == 0x2a) DeviceIoctl(Q2QFP_IOCTL_HW_RESET, 0);
        else if (*op == 0) return S_OK;
        Sleep(*op == 3 ? 200 : 10);   /* 3 = lift the finger */
    }
    return WINBIO_E_DEVICE_FAILURE;
}

static ULONG NextIndex(VOID)
{
    MAP_ENTRY m[MAX_FINGERS];
    DWORD len = 0, n, i;
    ULONG idx;
    ReadAll(L"map.bin", (BYTE *)m, sizeof(m), &len);
    n = len / sizeof(MAP_ENTRY);
    /* TA bio_idx (enroll_init +0x10c -> ctx+0x198) must be 1..4: encode_each_templ_ver3 answers 0x33 ("bioIndex is invalid")
     * at 100 % otherwise (fpg9, index 0). Map entries without a template (2026-12-07, index 0) are never reused. */
    for (idx = 1; idx <= TA_MAX_FINGERS; idx++) {
        for (i = 0; i < n && m[i].Index != (LONG)idx; i++) { }
        if (i == n) return idx;
    }
    return TA_MAX_FINGERS;
}

HRESULT FlowEnrollBegin(VOID)
{
    EnterCriticalSection(&Lock);
    EnrollActive = TRUE;
    EnrollInitDone = FALSE;
    EnrollPercent = 0;
    EnrollIndex = NextIndex();
    LeaveCriticalSection(&Lock);
    FlowLog("enroll begin index %lu", EnrollIndex);
    return S_OK;
}

HRESULT FlowArm(WINBIO_BIR_PURPOSE purpose)
{
    HRESULT hr;
    ULONG op = 0;
    DWORD e;
    BOOL enroll = (purpose & WINBIO_PURPOSE_ENROLL) != 0 || (EnrollActive && !(purpose & (WINBIO_PURPOSE_VERIFY | WINBIO_PURPOSE_IDENTIFY)));
    InterlockedExchange(&CancelReq, 0);     /* 0.3.7: a new capture starts: forget an earlier cancel */
    EnterCriticalSection(&Lock);
    if (!FlowReady()) { LeaveCriticalSection(&Lock); return WINBIO_E_DEVICE_FAILURE; }
    if (enroll) {
        if (!EnrollInitDone) {
            hr = Session(TRUE);
            if (FAILED(hr)) { LeaveCriticalSection(&Lock); FlowLog("arm enroll: session failed 0x%08lx", hr); return hr; }
            e = EnrollInit("enroll_init", EnrollIndex);
            if (e) { LeaveCriticalSection(&Lock); return HRESULT_FROM_WIN32(e); }
            EnrollInitDone = TRUE;
            EnrollCancelled = FALSE;
            NextOp = 1;
        } else if (EnrollCancelled) {
            e = EnrollInit("enroll_init(after cancel)", EnrollIndex);
            if (e) { LeaveCriticalSection(&Lock); return HRESULT_FROM_WIN32(e); }
            EnrollCancelled = FALSE;
            NextOp = 1;
        }
    } else {
        DWORD tl = 0;
        LONG ti;
        LastMatch = -1;
        IdentifyIndex = -1;
        ti = LoadAllTemplates(&tl);
        if (ti >= 0 && SUCCEEDED(Session(FALSE))) {
            e = SendIdentifyInit("identify_init", tl);
            if (e) { LeaveCriticalSection(&Lock); return HRESULT_FROM_WIN32(e); }
            IdentifyIndex = ti;
            NextOp = 1;
        } else {
            FlowLog("identify: template %ld (%lu B), no identify without key and template: touch detection only", ti, tl);
        }
    }
    FdtOnly = FALSE;
    {
        BOOL sawCap = FALSE;
        if (!enroll && IdentifyIndex < 0) { hr = S_OK; op = 0; }
        else hr = DoLoop(enroll, &op, &sawCap);
        /* 0.4.0: if finger was still resting at FlowArm time, identify_do ran op 5/6 -> op 0 immediately; persist any valid
         * template update and re-arm identify (up to 3 times) instead of dropping into FdtOnly ("nothing enrolled"). */
        if (SUCCEEDED(hr) && !enroll && IdentifyIndex >= 0 && op == 0 && sawCap) {
            ULONG retry;
            for (retry = 0; retry < 3 && SUCCEEDED(hr) && op == 0 && sawCap && !FlowStopping(); retry++) {
                ULONG st = *(ULONG *)(Rsp + 4), w14 = *(ULONG *)(Rsp + 0x14), ul = *(ULONG *)(Rsp + 0x96038);
                DWORD tl2 = 0;
                if (st == 0 && w14 >= 1 && w14 <= TA_MAX_FINGERS && IdentifySet[w14] && ul && ul <= TEMPL_SINGLE_MAX) {
                    WriteTemplate(w14, Rsp + 0x38, ul);
                }
                FlowLog("identify: immediate capture during arm (st 0x%lx idx %lu upd %lu): re-arming (%lu/3)", st, w14, ul, retry + 1);
                ZeroMemory(Req, 0x40);
                Call("cancel(arm-rearm)", TA_CANCEL, 0x40, 0x40);
                if (IrqLevel() == 1) Sleep(200);
                FpKeyChain(&Ta, SensorType, FlowLog);
                if (LoadAllTemplates(&tl2) < 0) { IdentifyIndex = -1; break; }
                e = SendIdentifyInit("identify_init(arm-rearm)", tl2);
                if (e) { hr = HRESULT_FROM_WIN32(e); break; }
                NextOp = 1;
                sawCap = FALSE;
                hr = DoLoop(FALSE, &op, &sawCap);
            }
        }
    }
    if (SUCCEEDED(hr) && enroll && op == 0 && EnrollPercent < 100) {
        /* 2026-12-07 user test 2 (adapter.log 14:19-14:21): after a sample closes (op 0, 5 %), enroll_do 1 only repeats that
         * op 0 response and finger detection is not re-armed, so the second capture waited for an interrupt that never came.
         * Seen in the same log: cancel + enroll_init + enroll_do 1 answers op 4 again and the TA keeps the progress
         * (count 1 -> 2, 5 % -> 10 % on the next touch). Re-arm that way. */
        ZeroMemory(Req, 0x40);
        Call("cancel(rearm)", TA_CANCEL, 0x40, 0x40);
        e = EnrollInit("enroll_init(rearm)", EnrollIndex);
        if (e) { LeaveCriticalSection(&Lock); return HRESULT_FROM_WIN32(e); }
        NextOp = 1;
        hr = DoLoop(TRUE, &op, NULL);
        FlowLog("enroll re-arm: hr 0x%08lx op %lu", hr, op);
    }
    if (SUCCEEDED(hr) && !enroll && op == 0) {
        /* fpt1 + the first Hello test: with nothing enrolled identify_do answers op 0 at once and never arms finger detection,
         * so Hello's 'touch the sensor' step waited forever. Arm detection through enroll (enroll_do 1 -> op 4), report the
         * touch as an identify capture without match, and cancel the enroll afterwards (nothing is finalised). */
        if (IdentifyIndex >= 0) {
            /* identify_do with a template answered op 0 at once: nothing to wait for; treat as no match */
            FlowLog("identify: op 0 right after identify_init with a template");
        }
        ZeroMemory(Req, 0x40);
        Call("cancel", TA_CANCEL, 0x40, 0x40);
        ZeroMemory(Req, 0x180);
        *(ULONG *)(Req + 8) = NextIndex();
        e = Call("enroll_init(fdt)", TA_ENROLL_INIT, 0x180, 0x40);
        if (!e) {
            NextOp = 1;
            hr = DoLoop(TRUE, &op, NULL);
            FdtOnly = SUCCEEDED(hr) && op == OP_WAIT_IRQ;
        } else hr = HRESULT_FROM_WIN32(e);
        FlowLog("identify with nothing enrolled: finger detection through enroll hr 0x%08lx op %lu fdt %d", hr, op, FdtOnly);
    }
    LeaveCriticalSection(&Lock);
    FlowLog("arm %s: hr 0x%08lx op %lu", enroll ? "enroll" : "identify", hr, op);
    return hr;
}

HRESULT FlowFinish(WINBIO_BIR_PURPOSE purpose, PWINBIO_REJECT_DETAIL reject)
{
    HRESULT hr;
    ULONG op = 0, before = EnrollPercent;
    BOOL enroll = (purpose & WINBIO_PURPOSE_ENROLL) != 0 || (EnrollActive && !(purpose & (WINBIO_PURPOSE_VERIFY | WINBIO_PURPOSE_IDENTIFY)));
    *reject = 0;
    EnterCriticalSection(&Lock);
    if (!enroll && FdtOnly) {
        FdtOnly = FALSE;
        ZeroMemory(Req, 0x40);
        Call("cancel(fdt)", TA_CANCEL, 0x40, 0x40);
        LastMatch = -1;
        NextOp = 1;
        FlowLog("identify with nothing enrolled: finger seen, no match");
        LeaveCriticalSection(&Lock);
        return S_OK;
    }
    hr = DoLoop(enroll, &op, NULL);
    if (SUCCEEDED(hr) && enroll && op == 0 && EnrollPercent == before && EnrollPercent < 100 && *(ULONG *)(Rsp + 4) == 0x27) {
        /* 0.3.6: a capture the TA could not use (finger still resting after the previous sample) is not reported to WinBio,
         * which counts every capture; re-arm and wait for a new touch inside this capture, at most 3 times / 8 s. */
        ULONG k;
        ULONGLONG end = GetTickCount64() + 8000;
        for (k = 0; k < 3 && GetTickCount64() < end; k++) {
            DWORD e;
            ZeroMemory(Req, 0x40);
            Call("cancel(0x27)", TA_CANCEL, 0x40, 0x40);
            e = EnrollInit("enroll_init(0x27)", EnrollIndex);
            if (e) break;
            NextOp = 1;
            hr = DoLoop(TRUE, &op, NULL);
            if (FAILED(hr) || op != OP_WAIT_IRQ) break;
            if (!WaitRetouch((DWORD)(end - GetTickCount64()))) { FlowLog("enroll 0x27: no new touch in time"); break; }
            hr = DoLoop(TRUE, &op, NULL);
            FlowLog("enroll 0x27 retry %lu: hr 0x%08lx op %lu status 0x%lx percent %lu", k + 1, hr, op, *(ULONG *)(Rsp + 4), EnrollPercent);
            if (FAILED(hr) || op != 0 || EnrollPercent != before || *(ULONG *)(Rsp + 4) != 0x27) break;
        }
        if (op == OP_WAIT_IRQ) {
            /* left armed without a new touch: cancel it; the next WinBio capture sends enroll_init again (progress kept) */
            ZeroMemory(Req, 0x40);
            Call("cancel(0x27 end)", TA_CANCEL, 0x40, 0x40);
            EnrollCancelled = TRUE;
            hr = S_OK;
        }
    }
    if (SUCCEEDED(hr) && !enroll) {
        /* 2026-12-12 (RE of libbauthtzcommon BAuth_Identify_Do + libbauthserver FPBAuthService::identify, sp12b on the phone):
         * response +0 opcode, +4 status (the TA's decision: 0 = identified, 0x20 = no match, 0x27 = unusable capture),
         * +8 out param (-1 while waiting), +0x10 score, +0x14 MATCHED biometric index (the HAL stores the updated template under
         * it), updated template at +0x38 (len +0x96038). A match is status 0 AND matched index == the TA index of the template
         * passed to identify_init; anything else is a reject (security rule: never accept a finger the TA did not match). */
        ULONG st = *(ULONG *)(Rsp + 4), w10 = *(ULONG *)(Rsp + 0x10), w14 = *(ULONG *)(Rsp + 0x14), ul = *(ULONG *)(Rsp + 0x96038);
        if (op == 0 && IdentifyIndex >= 1 && (st == 0x27 || (st == 0 && (w14 < 1 || w14 > TA_MAX_FINGERS)))) {
            /* 0.3.7: not a usable capture (the line was already high at arm time, or the finger is still resting): no result
             * to WinBio; re-arm identify (same templates) and wait silently for a real lift + touch, until WinBio cancels */
            DWORD tl2 = 0;
            ULONG k;
            /* 0.3.8: no count or time limit (the lock screen waits for a touch as long as it is shown): every 60 s without a
             * touch the identify is simply re-armed, silently; only WinBio's cancel / detach / stop (FlowAbort) ends it */
            for (k = 0; !CancelReq; k++) {
                DWORD e;
                FlowLog("identify: unusable capture (status 0x%lx index %lu): re-arm and wait for a new touch", st, w14);
                ZeroMemory(Req, 0x40);
                Call("cancel(id-rearm)", TA_CANCEL, 0x40, 0x40);
                FpKeyChain(&Ta, SensorType, FlowLog);
                if (LoadAllTemplates(&tl2) < 0) break;
                e = SendIdentifyInit("identify_init(rearm)", tl2);
                if (e) break;
                NextOp = 1;
                hr = DoLoop(FALSE, &op, NULL);
                if (FAILED(hr) || op != OP_WAIT_IRQ) break;
                if (!WaitRetouch(60000)) {
                    if (CancelReq) { FlowLog("identify: wait ended by WinBio (cancel, detach or stop)"); hr = WINBIO_E_CANCELED; break; }
                    FlowLog("identify: no touch in 60 s: re-arm silently");
                    st = 0x27; w14 = 0;
                    continue;
                }
                hr = DoLoop(FALSE, &op, NULL);
                if (FAILED(hr)) break;
                st = *(ULONG *)(Rsp + 4); w10 = *(ULONG *)(Rsp + 0x10); w14 = *(ULONG *)(Rsp + 0x14); ul = *(ULONG *)(Rsp + 0x96038);
                if (!(op == 0 && (st == 0x27 || (st == 0 && (w14 < 1 || w14 > TA_MAX_FINGERS))))) break;
            }
            if (SUCCEEDED(hr) && CancelReq) hr = WINBIO_E_CANCELED;   /* 0.3.8: ended by WinBio between two waits: a cancel, not a result */
            if (FAILED(hr)) { IdentifyIndex = -1; LeaveCriticalSection(&Lock); return hr; }
        }
        LastMatch = (op == 0 && st == 0 && w14 >= 1 && w14 <= TA_MAX_FINGERS && IdentifySet[w14]) ? (LONG)w14 : -1;
        FlowLog("identify result status 0x%lx w10 %lu w14 %lu upd %lu -> match %ld", st, w10, w14, ul, LastMatch);
        if (LastMatch >= 0 && ul && ul <= TEMPL_SINGLE_MAX) {
            WriteTemplate((ULONG)LastMatch, Rsp + 0x38, ul);
        }
        IdentifyIndex = -1;
    }
    if (SUCCEEDED(hr) && enroll && EnrollPercent == before && EnrollPercent < 100) *reject = WINBIO_FP_POOR_QUALITY;
    LeaveCriticalSection(&Lock);
    return hr;
}

/* 0.3.8: called first by every WinBio teardown callback (cancel, detach, clear context, deactivate): ends a silent wait inside
 * FlowFinish within 15 ms, without taking the lock that FlowFinish holds */
VOID FlowAbort(VOID)
{
    InterlockedExchange(&CancelReq, 1);
}

/* 0.3.9: TRUE when WinBio asked for a cancel/detach (FlowAbort) or the biometric service is stopping (service stop, restart,
 * Windows shutdown); the service state is read at most every 250 ms */
BOOL FlowStopping(VOID)
{
    static SC_HANDLE scm, svc;
    static ULONGLONG next;
    static BOOL stopping;
    SERVICE_STATUS ss;
    if (CancelReq) return TRUE;
    if (GetTickCount64() < next) return stopping;
    next = GetTickCount64() + 250;
    if (!svc) {
        if (!scm) scm = OpenSCManagerW(NULL, NULL, SC_MANAGER_CONNECT);
        if (scm) svc = OpenServiceW(scm, L"WbioSrvc", SERVICE_QUERY_STATUS);
    }
    stopping = svc && QueryServiceStatus(svc, &ss) && ss.dwCurrentState == SERVICE_STOP_PENDING;
    if (stopping) FlowAbort();
    return stopping;
}

VOID FlowCancel(VOID)
{
    InterlockedExchange(&CancelReq, 1);
    EnterCriticalSection(&Lock);
    if (Open) {
        ZeroMemory(Req, 0x40);
        Call("cancel", TA_CANCEL, 0x40, 0x40);
        if (EnrollActive && EnrollInitDone) { EnrollCancelled = TRUE; FlowLog("cancel during enrollment at %lu %%: enroll_init again at the next arm", EnrollPercent); }
    }
    LeaveCriticalSection(&Lock);
}

HRESULT FlowEnrollStatus(PWINBIO_REJECT_DETAIL reject)
{
    *reject = 0;
    return EnrollPercent >= 100 ? S_OK : WINBIO_I_MORE_DATA;
}

SIZE_T FlowEnrollSamplesHint(VOID) { return 40; }   /* 5 % per accepted touch (fpt1); 0.3.6: 40, Hello stops after about hint + 1 captures */

ULONG FlowEnrollPercent(VOID) { return EnrollPercent > 100 ? 100 : EnrollPercent; }

HRESULT FlowEnrollCommit(PWINBIO_IDENTITY id, WINBIO_BIOMETRIC_SUBTYPE sub, LONG *index)
{
    MAP_ENTRY m[MAX_FINGERS];
    DWORD len = 0, n, e, outLen;
    EnterCriticalSection(&Lock);
    if (EnrollPercent < 100) { LeaveCriticalSection(&Lock); return WINBIO_E_INCORRECT_SENSOR_POOL; }
    ZeroMemory(Req, 0x40);
    *(ULONG *)(Req + 8) = 1;          /* as q2q_fptest full (HAL BAuth_Enroll_Final) */
    e = Call("enroll_final", TA_ENROLL_FINAL, 0x40, 0xa040);
    if (e) { LeaveCriticalSection(&Lock); return HRESULT_FROM_WIN32(e); }
    outLen = *(ULONG *)(Rsp + 0xa00c);
    FlowLog("enroll_final status 0x%lx out len %lu", *(ULONG *)(Rsp + 4), outLen);
    if (outLen && outLen <= 0xa000) WriteAll(L"meta.bin", Rsp + 0xc, outLen);
    ReadAll(L"map.bin", (BYTE *)m, sizeof(m), &len);
    n = len / sizeof(MAP_ENTRY);
    if (n >= MAX_FINGERS) n = MAX_FINGERS - 1;
    m[n].Index = (LONG)EnrollIndex;
    m[n].SubFactor = sub;
    m[n].Identity = *id;
    WriteAll(L"map.bin", (BYTE *)m, (n + 1) * sizeof(MAP_ENTRY));
    *index = (LONG)EnrollIndex;
    EnrollActive = FALSE;
    EnrollInitDone = FALSE;
    LeaveCriticalSection(&Lock);
    return S_OK;
}

LONG FlowLastMatch(VOID) { return LastMatch; }

BOOL FlowIdentityForIndex(LONG index, PWINBIO_IDENTITY id, PWINBIO_BIOMETRIC_SUBTYPE sub)
{
    MAP_ENTRY m[MAX_FINGERS];
    DWORD len = 0, i;
    ReadAll(L"map.bin", (BYTE *)m, sizeof(m), &len);
    for (i = 0; i < len / sizeof(MAP_ENTRY); i++) {
        if (m[i].Index == index) { *id = m[i].Identity; *sub = (WINBIO_BIOMETRIC_SUBTYPE)m[i].SubFactor; return TRUE; }
    }
    return FALSE;
}
