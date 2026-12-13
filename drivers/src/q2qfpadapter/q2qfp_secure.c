/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_secure (2026-12-12): see q2qfp_secure.h. The keymaster64 and HwVault code moved here from q2q_fptest.c unchanged except
 * for the log function.
 * 2026-12-13: one start-up at a time across threads and processes (mutex Global\\q2qfp-secure; the K250A accepts one
 * CORE_OPEN per power cycle), and the SPU path is ready only after q2qspss sp14 publishes NVM READY of this boot. */
#include <windows.h>
#include <stdio.h>
#include <stdarg.h>
#include <setupapi.h>
#include "q2qfp_ta.h"
#include "q2qfp_ese.h"
#include "q2qfp_secure.h"

static VOID DefaultLog(const char *fmt, ...) { va_list ap; va_start(ap, fmt); vprintf(fmt, ap); va_end(ap); }
static SECURE_LOG SLog = DefaultLog;
VOID SecureSetLog(SECURE_LOG log) { SLog = log ? log : DefaultLog; }
#define printf SLog

static BYTE *Buf(DWORD n) { return (BYTE *)VirtualAlloc(NULL, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); }
static const GUID HvGuid = { 0x3c8e1f2b, 0x6d4a, 0x4b7e, { 0x8e, 0x19, 0x2a, 0x5f, 0x7c, 0x0d, 0x9b, 0x63 } };

/* ---- 2026-12-09 'kmcfg': keymaster64 (km41.mbn, UID 0x96, app name 'keymaster64', already loaded in TZ) answers every
 * StrongBox command (SB_WRAP 0x51a, used by HwVault GENERATE/SET ROT) with -64 KM_ERROR_KEYMASTER_NOT_CONFIGURED until the normal
 * world sends KM_NEW_CONFIGURE 0x2116 (the Android keymaster HAL does it once per boot). Read from km41 (local RE): the command
 * table entry of 0x2116 neither requires CONFIGURE nor opens storage; its handler (deserializeConfigure) only stores the three values
 * in RAM and sets the 'configured' flag (a missing tag disables keymaster64 for this boot). Message (new-style, cmd >= 0x2000):
 * request [u32 0x2116][CBOR map {0x16: 3, 0x300002c1: OS_VERSION, 0x300002c2: OS_PATCHLEVEL, 0x300002ce: VENDOR_PATCHLEVEL}],
 * response [u32 ret][u32 out_len][CBOR]. Values must be the ones Android reports (getprop), never invented or higher.
 * The service is QcTrEE AdditionalSecureServices\{A71C3E52-9B04-4E1D-8C6F-2D5B7E9A1F30} with LoadApp 0 (lookup of the loaded
 * app by name). */
static const GUID KmGuid = { 0xa71c3e52, 0x9b04, 0x4e1d, { 0x8c, 0x6f, 0x2d, 0x5b, 0x7e, 0x9a, 0x1f, 0x30 } };

static DWORD CborUint(BYTE *p, ULONG v)
{
    if (v < 24) { p[0] = (BYTE)v; return 1; }
    if (v < 0x100) { p[0] = 0x18; p[1] = (BYTE)v; return 2; }
    if (v < 0x10000) { p[0] = 0x19; p[1] = (BYTE)(v >> 8); p[2] = (BYTE)v; return 3; }
    p[0] = 0x1a; p[1] = (BYTE)(v >> 24); p[2] = (BYTE)(v >> 16); p[3] = (BYTE)(v >> 8); p[4] = (BYTE)v; return 5;
}

int KmConfigure(ULONG osv, ULONG ospl, ULONG vpl)
{
    Q2QFP_TA km;
    BYTE *req = Buf(0x1000), *rsp = Buf(0x1000);
    DWORD e, n = 4, i;
    e = TaOpenGuid(&km, &KmGuid);
    printf("---- keymaster64 service open err %lu if=%lu ver=%lu.%lu ----\n", e, km.InterfaceVersion, km.Major, km.Minor);
    if (e) return 1;
    *(ULONG *)req = 0x2116;
    req[n++] = 0xa4;   /* map, 4 pairs */
    n += CborUint(req + n, 0x16); n += CborUint(req + n, 3);
    n += CborUint(req + n, 0x300002c1); n += CborUint(req + n, osv);
    n += CborUint(req + n, 0x300002c2); n += CborUint(req + n, ospl);
    n += CborUint(req + n, 0x300002ce); n += CborUint(req + n, vpl);
    printf("CONFIGURE os_version %lu os_patchlevel %lu vendor_patchlevel %lu, request %lu bytes:", osv, ospl, vpl, n);
    for (i = 0; i < n; i++) printf(" %02x", req[i]);
    printf("\n");
    e = TaSend(&km, req, n, rsp, 0x1000);
    printf("CONFIGURE: err %lu written %llu ret %ld (0x%lx) out_len %lu\n", e, km.LastWritten, *(LONG *)rsp, *(ULONG *)rsp, *(ULONG *)(rsp + 4));
    TaClose(&km);
    VirtualFree(req, 0, MEM_RELEASE);
    VirtualFree(rsp, 0, MEM_RELEASE);
    return e ? 1 : 0;
}

/* ---- 2026-12-10 'kminit': the keymaster64 start-up order of the Ubuntu port's el721-secure-owner.c (BSD-3, the
 * user's repo), without the 0x20d DMA bind (needs a TZ memory object; not available on this path yet): 0x200 version (4 B),
 * 0x207 negotiation {0x207, 4, 5, 4, 5} (24 B), 0x215 (12 B, zero), 0x3121 SetVersion {a1 0b 18 c8} (status ignored, as
 * stock), then the 0x2116 CONFIGURE of 'kmcfg'. Each response's first words are printed. Read-only queries and RAM settings. */
static int KmSend(Q2QFP_TA *km, const char *what, const BYTE *req, DWORD n)
{
    BYTE *rsp = Buf(0x1000);
    DWORD e = TaSend(km, req, n, rsp, 0x1000), i;
    printf("%s: err %lu written %llu ret %ld words", what, e, km->LastWritten, *(LONG *)rsp);
    for (i = 0; i < 6; i++) printf(" %08lx", ((ULONG *)rsp)[i]);
    printf("\n");
    VirtualFree(rsp, 0, MEM_RELEASE);
    return e ? -1 : *(LONG *)rsp;
}

int KmInit(ULONG osv, ULONG ospl, ULONG vpl)
{
    Q2QFP_TA km;
    BYTE req[64];
    DWORD e = TaOpenGuid(&km, &KmGuid);
    printf("---- kminit: keymaster64 service open err %lu ----\n", e);
    if (e) return 1;
    ZeroMemory(req, sizeof(req)); *(ULONG *)req = 0x200;
    KmSend(&km, "0x200 version", req, 4);
    ZeroMemory(req, sizeof(req)); ((ULONG *)req)[0] = 0x207; ((ULONG *)req)[1] = 4; ((ULONG *)req)[2] = 5; ((ULONG *)req)[3] = 4; ((ULONG *)req)[4] = 5;
    KmSend(&km, "0x207 negotiate", req, 24);
    {
        /* 0x20d DMA bind: {u32 0x20d, u64 physical address (offset 4, where the stock memory-object send writes it), u32 20480}.
         * The 20 KiB buffer is q2qspss's (sp11): never mapped by Windows, SCM-assigned to CP_SPSS_SP_SHARED, published in
         * HKLM\SYSTEM\CurrentControlSet\Services\Q2qSpss\Parameters\KmDmaPa. Without it the bind is skipped. */
        ULONGLONG pa = 0;
        DWORD cb = sizeof(pa), type = 0;
        LONG rr = RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\Q2qSpss\\Parameters", L"KmDmaPa",
                               RRF_RT_REG_QWORD, &type, &pa, &cb);
        if (rr != ERROR_SUCCESS || !pa) printf("0x20d DMA bind: skipped (KmDmaPa %ld)\n", rr);
        else {
            ZeroMemory(req, sizeof(req)); *(ULONG *)req = 0x20d; memcpy(req + 4, &pa, 8); *(ULONG *)(req + 12) = 20480;
            printf("0x20d DMA bind: buffer pa 0x%llx, 20480 bytes\n", pa);
            KmSend(&km, "0x20d DMA bind", req, 16);
        }
    }
    ZeroMemory(req, sizeof(req)); *(ULONG *)req = 0x215;
    KmSend(&km, "0x215", req, 12);
    ZeroMemory(req, sizeof(req)); *(ULONG *)req = 0x3121; req[4] = 0xa1; req[5] = 0x0b; req[6] = 0x18; req[7] = 0xc8;
    KmSend(&km, "0x3121 SetVersion (status ignored)", req, 8);
    TaClose(&km);
    return KmConfigure(osv, ospl, vpl);
}


/* ---- 2026-12-09 'eseopen' / 'hvrestore': One UI restores HwVault's credentials from the K250A secure element
 * instead of generating a root (the user's Ubuntu SM8550 port, el721-qtee.c BSD-3, for the sequence). Per credential:
 * CORE_OPEN + SELECT SECURE_NVM + GET CHALLENGE (fresh nonce), HwVault 0x2714 SIGN_GET {HV_TAG_CRED_INDEX 0x01000005, HV_TAG_NONCE
 * 0x0200000a} -> signed request 0x02000007 (77 B) + request hash 0x02000008 (32 B), authenticated GET from the SE, HwVault 0x2715
 * VERIFY_GET {HV_TAG_UPDATE_CRED 0x0100000e = persistent, 0x02000007, credential 0x02010006, response hash 0x02000009}. Success
 * needs result 0 AND the diagnostic 'set_cached_cred id=N, persistent=P, ret=0' (VERIFY_GET alone reports 0 even when caching
 * fails). Order 0 (persistent), 1 (persistent), 11 (ordinary); STOP at the first failure, never retry an authenticated GET.
 * Secret bytes (nonce, signed request, hashes, credentials) are never printed or written. HwVault wire buffers are 41088 bytes. */
#define HV_WIRE 41088u
static ULONG HvU32(const BYTE *p, DWORD o) { ULONG v; memcpy(&v, p + o, 4); return v; }
static void HvPut(BYTE *p, DWORD o, ULONG v) { memcpy(p + o, &v, 4); }

/* send one HwVault request; prints result/log items only (no secret payloads); returns result item or 0xFFFFFFFF */
static ULONG HvWire(Q2QFP_TA *hv, const BYTE *req, BYTE *rsp, int *cacheOk, ULONG wantIdx, int wantPersistent)
{
    BYTE *in = Buf(HV_WIRE);
    DWORD e, off, end;
    ULONG ret = 0xFFFFFFFF;
    memcpy(in, req, 8 + HvU32(req, 4));
    e = TaSend(hv, in, HV_WIRE, rsp, HV_WIRE);
    SecureZeroMemory(in, HV_WIRE);
    VirtualFree(in, 0, MEM_RELEASE);
    printf("hv cmd 0x%lx: err %lu rsp len %lu\n", HvU32(req, 0), e, HvU32(rsp, 4));
    if (e || HvU32(rsp, 4) > HV_WIRE - 8) return ret;
    end = 8 + HvU32(rsp, 4);
    for (off = 8; off + 8 <= end;) {
        ULONG tag = HvU32(rsp, off), v = HvU32(rsp, off + 4);
        if ((tag >> 24) == 1) { printf("  item 0x%08lx int %lu\n", tag, v); if (tag == 0x01000001) ret = v; off += 8; continue; }
        if ((tag >> 24) != 2 || v > end - off - 8) { printf("  malformed item 0x%08lx\n", tag); break; }
        if (tag == 0x02010006 || tag == 0x02000007 || tag == 0x02000008 || tag == 0x02000009 || tag == 0x0200000a || tag == 0x0200000f)
            printf("  item 0x%08lx: %lu bytes (not shown)\n", tag, v);
        else {
            DWORD i, pr = 1;
            for (i = 0; i < v; i++) { BYTE c = rsp[off + 8 + i]; if (c && (c < 0x20 || c > 0x7e) && c != '\n' && c != '\r') { pr = 0; break; } }
            if (pr) {
                char line[512];
                DWORD n = v < sizeof(line) - 1 ? v : sizeof(line) - 1;
                memcpy(line, rsp + off + 8, n); line[n] = 0;
                printf("  item 0x%08lx text: %s\n", tag, line);
                if (cacheOk) {
                    const char *k = strstr(line, "set_cached_cred id=");
                    unsigned id, per, rc;
                    if (k && sscanf(k, "set_cached_cred id=%u, persistent=%u, ret=%u", &id, &per, &rc) == 3 && id == wantIdx && (int)per == wantPersistent)
                        *cacheOk = rc == 0 ? 1 : -(int)rc - 1;
                }
            } else printf("  item 0x%08lx bytes %lu\n", tag, v);
        }
        off += 8 + v;
    }
    printf("hv cmd 0x%lx result %lu\n", HvU32(req, 0), ret);
    return ret;
}

int HvRestoreOne(Q2QFP_TA *hv, BYTE idx, int persistent)
{
    BYTE *req = Buf(HV_WIRE), *rsp = Buf(HV_WIRE), nonce[32], sreq[77], rhash[32], cred[4096], resph[32];
    DWORD off, end, clen = 0, size;
    const BYTE *sp = NULL, *hp = NULL;
    int cache = 0, ok = 0;
    ULONG r;
    printf("---- restore credential %u (%s) ----\n", idx, persistent ? "persistent" : "ordinary");
    if (!EseOpenNvm(nonce)) goto out;
    HvPut(req, 0, 0x2714); HvPut(req, 4, 48);
    HvPut(req, 8, 0x01000005); HvPut(req, 12, idx);
    HvPut(req, 16, 0x0200000a); HvPut(req, 20, 32); memcpy(req + 24, nonce, 32);
    r = HvWire(hv, req, rsp, NULL, 0, 0);
    if (r != 0) goto out;
    end = 8 + HvU32(rsp, 4);
    for (off = 8; off + 8 <= end;) {
        ULONG tag = HvU32(rsp, off), v = HvU32(rsp, off + 4);
        if ((tag >> 24) == 1) { off += 8; continue; }
        if (tag == 0x02000007 && v == 77) sp = rsp + off + 8;
        if (tag == 0x02000008 && v == 32) hp = rsp + off + 8;
        off += 8 + v;
    }
    if (!sp || !hp) { printf("sign_get: no 77-byte signed request / 32-byte hash\n"); goto out; }
    memcpy(sreq, sp, 77); memcpy(rhash, hp, 32);
    if (!EseGetCredential(idx, persistent, sreq, rhash, cred, sizeof(cred), &clen, resph)) goto out;
    ZeroMemory(req, HV_WIRE); ZeroMemory(rsp, HV_WIRE);
    HvPut(req, 0, 0x2715);
    HvPut(req, 8, 0x0100000e); HvPut(req, 12, persistent ? 1 : 0);
    size = 16;
    HvPut(req, size, 0x02000007); HvPut(req, size + 4, 77); memcpy(req + size + 8, sreq, 77); size += 8 + 77;
    HvPut(req, size, 0x02010006); HvPut(req, size + 4, clen); memcpy(req + size + 8, cred, clen); size += 8 + clen;
    HvPut(req, size, 0x02000009); HvPut(req, size + 4, 32); memcpy(req + size + 8, resph, 32); size += 8 + 32;
    HvPut(req, 4, size - 8);
    r = HvWire(hv, req, rsp, &cache, idx, persistent);
    printf("verify_get credential %u: result %lu, cache ack %s\n", idx, r,
           cache == 1 ? "ret=0 (CACHED)" : cache == 0 ? "absent" : "error");
    if (cache < 0) printf("  set_cached_cred ret=%d%s\n", -cache - 1, -cache - 1 == 9936 ? " (StrongBox not configured)" : -cache - 1 == 9998 ? " (no SPL listener / SPU)" : "");
    ok = r == 0 && cache == 1;
out:
    SecureZeroMemory(nonce, sizeof(nonce)); SecureZeroMemory(sreq, sizeof(sreq)); SecureZeroMemory(rhash, sizeof(rhash));
    SecureZeroMemory(cred, sizeof(cred)); SecureZeroMemory(resph, sizeof(resph));
    SecureZeroMemory(req, HV_WIRE); SecureZeroMemory(rsp, HV_WIRE);
    VirtualFree(req, 0, MEM_RELEASE); VirtualFree(rsp, 0, MEM_RELEASE);
    printf("restore credential %u: %s\n", idx, ok ? "OK" : "FAILED");
    return ok;
}



DWORD SecureStartup(VOID)
{
    HKEY k;
    DWORD disp = 0, ready = 0, cb = sizeof(ready), e;
    Q2QFP_TA hv;
    int ok = 0;
    HANDLE mx;
    if (RegCreateKeyExW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\q2qfp\\Boot", 0, NULL, REG_OPTION_VOLATILE, KEY_QUERY_VALUE | KEY_SET_VALUE,
                        NULL, &k, &disp) != ERROR_SUCCESS) k = NULL;
    if (k && RegQueryValueExW(k, L"SecureReady", NULL, NULL, (BYTE *)&ready, &cb) == ERROR_SUCCESS && ready == 1) {
        printf("secure start-up: already done in this boot\n");
        RegCloseKey(k);
        return 0;
    }
    /* 2026-12-13: serialize with any other start-up (another q2q_fptest, a test run) and re-check the marker */
    mx = CreateMutexW(NULL, FALSE, L"Global\\q2qfp-secure");
    if (mx) {
        DWORD w = WaitForSingleObject(mx, 15 * 60 * 1000);
        if (w != WAIT_OBJECT_0 && w != WAIT_ABANDONED) { printf("secure start-up: mutex wait %lu: not attempted\n", w); CloseHandle(mx); if (k) RegCloseKey(k); return ERROR_BUSY; }
    } else printf("secure start-up: mutex error %lu (going on without it)\n", GetLastError());
    ready = 0; cb = sizeof(ready);
    if (k && RegQueryValueExW(k, L"SecureReady", NULL, NULL, (BYTE *)&ready, &cb) == ERROR_SUCCESS && ready == 1) {
        printf("secure start-up: already done in this boot (by another caller)\n");
        if (mx) { ReleaseMutex(mx); CloseHandle(mx); }
        RegCloseKey(k);
        return 0;
    }
    /* values as the phone's Android reports them (ro.build.version.release 15 -> 150000, security patch 2026-08 -> 202608,
     * vendor patch 2026-08-05 -> 20260805); keymaster64 needs all three */
    KmInit(150000, 202608, 20260805);
    e = EseOpen();
    printf("secure start-up: ese open err %lu\n", e);
    if (!e) {
        e = TaOpenGuid(&hv, &HvGuid);
        printf("secure start-up: hwvault open err %lu\n", e);
        if (!e) {
            ok = HvRestoreOne(&hv, 0, 1) && HvRestoreOne(&hv, 1, 1) && HvRestoreOne(&hv, 11, 0);
            TaClose(&hv);
        }
        EseClose();
    }
    printf("secure start-up: %s\n", ok ? "credential 11 cached" : "FAILED");
    if (ok && k) { ready = 1; RegSetValueExW(k, L"SecureReady", 0, REG_DWORD, (const BYTE *)&ready, sizeof(ready)); }
    if (k) RegCloseKey(k);
    if (mx) { ReleaseMutex(mx); CloseHandle(mx); }
    return ok ? 0 : ERROR_GEN_FAILURE;
}

/* 2026-12-13 (dsi1): read-only check of the volatile marker, for the WinBio adapter (no TrustZone call) */
BOOL SecureReady(VOID)
{
    DWORD ready = 0, cb = sizeof(ready);
    return RegGetValueW(HKEY_LOCAL_MACHINE, L"SOFTWARE\\q2qfp\\Boot", L"SecureReady", RRF_RT_REG_DWORD, NULL, &ready, &cb) == ERROR_SUCCESS && ready == 1;
}

static const GUID SplIface = { 0x9b73e85e, 0xca62, 0x4cce, { 0xa9, 0xbb, 0x01, 0x6e, 0x36, 0x2d, 0x7f, 0x18 } };

static BOOL SpuPathReady(VOID)
{
    ULONGLONG pa = 0;
    DWORD cb = sizeof(pa), type = 0;
    HDEVINFO h;
    SP_DEVICE_INTERFACE_DATA d;
    BOOL iface = FALSE;
    DWORD nvm = 0, cbn = sizeof(nvm);
    /* 2026-12-13: q2qspss sp14 sets this volatile value at NVM READY (the interface is enabled earlier, before GLINK starts) */
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\Q2qSpss\\Boot", L"NvmReady", RRF_RT_REG_DWORD, NULL, &nvm,
                     &cbn) != ERROR_SUCCESS || nvm != 1)
        return FALSE;
    if (RegGetValueW(HKEY_LOCAL_MACHINE, L"SYSTEM\\CurrentControlSet\\Services\\Q2qSpss\\Parameters", L"KmDmaPa", RRF_RT_REG_QWORD,
                     &type, &pa, &cb) != ERROR_SUCCESS || !pa)
        return FALSE;
    h = SetupDiGetClassDevsW(&SplIface, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    d.cbSize = sizeof(d);
    iface = SetupDiEnumDeviceInterfaces(h, NULL, &SplIface, 0, &d);
    SetupDiDestroyDeviceInfoList(h);
    return iface;
}

DWORD SecureStartupWait(DWORD waitSeconds)
{
    DWORD i;
    for (i = 0; !SpuPathReady(); i += 2) {
        if (i >= waitSeconds) { printf("secure start-up: SPU path not ready (q2qspss NVM READY / listener / DMA buffer) after %lu s: not attempted\n", i); return ERROR_NOT_READY; }
        Sleep(2000);
    }
    if (i) Sleep(5000);           /* the listener came up just now: let QcTrEE register it and the SPU reach NVM READY */
    return SecureStartup();
}
