/* SPDX-License-Identifier: GPL-2.0-only
 * q2q_fptest (2026-12-07): bench client of the TA securefp for the trial hooks (SYSTEM).
 * usage:
 *   q2q_fptest tc TYPE                         type_check (cmd 16)
 *   q2q_fptest raw CMD REQLEN RSPLEN [W1 W2 ..] request = u32 CMD, then the given u32 words (hex) from offset 4
 *   q2q_fptest prepare PARAM [IN.bin] [OUT.bin]  cmd 1 with data (default none); response data saved to OUT.bin
 *   q2q_fptest enroll-probe N                  enroll_init (0x180 zeros + cmd), then up to N enroll_do, then cancel
 *   q2q_fptest touch enroll|identify SECONDS PREP [META]   sensor + IRQ probe while the user touches (see Touch)
 *   q2q_fptest ident-probe N                   identify_init (all zero), then up to N identify_do, then cancel
 * Each TA call prints the Win32 result, BytesWritten and the first 0x40 response bytes (hex words).
 */
#include <windows.h>
#include "q2qfp_ese.h"
#include <stdio.h>
#include <stdlib.h>
#include "q2qfp_ta.h"

static Q2QFP_TA Ta;

static void Dump(const char *tag, DWORD err, const BYTE *rsp, DWORD len)
{
    DWORD i, n = len < 0x40 ? len : 0x40;
    printf("%s: err=%lu written=%llu rsp:", tag, err, Ta.LastWritten);
    for (i = 0; i + 4 <= n; i += 4) printf(" %08lx", *(const ULONG *)(rsp + i));
    printf("\n");
}

static BYTE *Buf(DWORD n) { BYTE *p = (BYTE *)VirtualAlloc(NULL, n, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE); return p; }

/* ---- 2026-12-07 'touch' probe (after the first user test: Windows Hello never saw the finger). Opens the q2qfp WBDI device
 * (keeps the sensor powered, reads the gpio38 level), drives the TA like the HAL and logs every response in full while the user
 * touches the sensor: is the finger interrupt raised, and what do the *_do responses look like after a touch. */
#include <setupapi.h>
#include <winioctl.h>
#include "../q2qfp/q2qfp_ioctl.h"
static DWORD Call(const char *tag, ULONG cmd, DWORD reqLen, DWORD rspLen, BYTE *req, BYTE **rspOut);
static const GUID FpIface = { 0xe2b5183a, 0x99ea, 0x4cc3, { 0xad, 0x6b, 0x80, 0xca, 0x8d, 0x71, 0x5b, 0x80 } };

static HANDLE OpenFpDevice(void)
{
    HDEVINFO h = SetupDiGetClassDevsW(&FpIface, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    SP_DEVICE_INTERFACE_DATA d;
    HANDLE f = INVALID_HANDLE_VALUE;
    if (h == INVALID_HANDLE_VALUE) return f;
    d.cbSize = sizeof(d);
    if (SetupDiEnumDeviceInterfaces(h, NULL, &FpIface, 0, &d)) {
        DWORD need = 0;
        SP_DEVICE_INTERFACE_DETAIL_DATA_W *det;
        SetupDiGetDeviceInterfaceDetailW(h, &d, NULL, 0, &need, NULL);
        det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)calloc(1, need + 8);
        if (det) {
            det->cbSize = sizeof(*det);
            if (SetupDiGetDeviceInterfaceDetailW(h, &d, det, need, NULL, NULL))
                f = CreateFileW(det->DevicePath, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            free(det);
        }
    }
    SetupDiDestroyDeviceInfoList(h);
    return f;
}

static BOOL FpState(HANDLE dev, Q2QFP_STATE *s)
{
    DWORD got = 0;
    ZeroMemory(s, sizeof(*s));
    return dev != INVALID_HANDLE_VALUE && DeviceIoControl(dev, Q2QFP_IOCTL_STATE, NULL, 0, s, sizeof(*s), &got, NULL);
}

static void Words(const char *tag, const BYTE *p, DWORD from, DWORD to)
{
    DWORD i;
    printf("  %s @%lx:", tag, from);
    for (i = from; i + 4 <= to; i += 4) printf(" %08lx", *(const ULONG *)(p + i));
    printf("\n");
}

/* touch MODE SECONDS PREP [META]: MODE enroll|identify; PREP = prepare param (1 with META file, 2 fresh) */
static int Touch(int argc, char **argv)
{
    int enroll = !strcmp(argv[2], "enroll");
    DWORD secs = (DWORD)atoi(argv[3]), prep = strtoul(argv[4], NULL, 0), i;
    HANDLE dev = OpenFpDevice();
    Q2QFP_STATE s;
    BYTE *req = Buf(0x96780), *rsp = Buf(0xa0100);
    ULONG op = 1, lastIrq = 0xFFFFFFFF, calls = 0;
    ULONGLONG t0 = GetTickCount64(), tEnd = t0 + secs * 1000ull;
    DWORD e;
    printf("fp device open %s err %lu\n", dev == INVALID_HANDLE_VALUE ? "FAIL" : "ok", dev == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    if (dev != INVALID_HANDLE_VALUE) {
        ULONG on = 1;
        DWORD got = 0;
        BOOL ok = DeviceIoControl(dev, Q2QFP_IOCTL_POWER, &on, sizeof(on), NULL, 0, &got, NULL);
        printf("power on ok=%d err=%lu\n", ok, ok ? 0 : GetLastError());
    }
    if (FpState(dev, &s)) printf("state powered %lu result 0x%lx L16 0x%lx irq %lu count %lu rstpad 0x%lx irqpad 0x%lx\n", s.Powered, s.PowerResult, s.L16, s.Irq, s.IrqCount, s.ResetPad, s.IrqPad);
    {
        ULONG st = 0, res = 0;
        e = TaTypeCheck(&Ta, 7, &st, &res);
        printf("type_check err %lu status 0x%lx result 0x%lx\n", e, st, res);
    }
    ZeroMemory(req, 0xa040);
    *(ULONG *)(req + 8) = prep;
    if (prep == 1 && argc > 5) {
        FILE *f = fopen(argv[5], "rb");
        if (f) { DWORD n = (DWORD)fread(req + 0xc, 1, 0xa000, f); fclose(f); *(ULONG *)(req + 0xa00c) = n; printf("prepare meta %lu bytes\n", n); }
    }
    Call("prepare", TA_PREPARE, 0xa040, 0xa040, req, NULL);
    if (enroll) {
        ZeroMemory(req, 0x180);
        Call("enroll_init", TA_ENROLL_INIT, 0x180, 0x40, req, NULL);
    } else {
        ZeroMemory(req, 0x96780);
        Call("identify_init", TA_IDENTIFY_INIT, 0x96780, 0x1c0, req, &rsp);
        Words("identify_init rsp", rsp, 0, 0x40);
    }
    while (GetTickCount64() < tEnd && calls < 60) {
        BYTE *r = NULL;
        ZeroMemory(req, 0x40);
        *(ULONG *)(req + 8) = op;
        printf("[t+%llu ms] do op_in %lu\n", GetTickCount64() - t0, op);
        e = Call(enroll ? "enroll_do" : "identify_do", enroll ? TA_ENROLL_DO : TA_IDENTIFY_DO, 0x40, enroll ? 0xa0040 : 0xa00c0, req, &r);
        calls++;
        if (e || !r) break;
        Words("rsp", r, 0x40, 0x80);
        Words("rsp", r, enroll ? 0xa0000 : 0xa0000, enroll ? 0xa0040 : 0xa00c0);
        op = *(ULONG *)r;
        VirtualFree(r, 0, MEM_RELEASE);
        if (op == 4) {
            /* wait for gpio38 high (finger), logging level changes */
            ULONGLONG w0 = GetTickCount64();
            BOOL hit = FALSE;
            while (GetTickCount64() < tEnd) {
                if (FpState(dev, &s)) {
                    if (s.Irq != lastIrq) { printf("[t+%llu ms] irq level %lu (count %lu)\n", GetTickCount64() - t0, s.Irq, s.IrqCount); lastIrq = s.Irq; }
                    if (s.Irq == 1) { hit = TRUE; break; }
                }
                Sleep(5);
            }
            printf("[t+%llu ms] wait irq %s after %llu ms\n", GetTickCount64() - t0, hit ? "HIGH" : "timeout", GetTickCount64() - w0);
            if (!hit) break;
        } else if (op == 0) {
            printf("op 0: TA finished this round\n");
            break;
        } else {
            Sleep(20);
        }
    }
    for (i = 0; i < 1; i++) {
        ZeroMemory(req, 0x40);
        Call("cancel", TA_CANCEL, 0x40, 0x40, req, NULL);
    }
    if (FpState(dev, &s)) printf("state end irq %lu count %lu\n", s.Irq, s.IrqCount);
    if (dev != INVALID_HANDLE_VALUE) CloseHandle(dev);
    return 0;
}

static DWORD Call(const char *tag, ULONG cmd, DWORD reqLen, DWORD rspLen, BYTE *req, BYTE **rspOut)
{
    BYTE *rsp = Buf(rspLen);
    ULONGLONG t0 = GetTickCount64();
    DWORD e;
    *(ULONG *)req = cmd;
    e = TaSend(&Ta, req, reqLen, rsp, rspLen);
    printf("[%llu ms] ", GetTickCount64() - t0);
    Dump(tag, e, rsp, rspLen);
    if (rspOut) *rspOut = rsp; else VirtualFree(rsp, 0, MEM_RELEASE);
    return e;
}


/* ---- 2026-12-07 evening 'full': the HAL sequence with the key chain (q2qfp_key.c), user id and store path, while the user
 * touches: enroll to 100 % (template from enroll_do: data at +0x1c, length at +0x9601c), enroll_final, then identify_init with
 * that template (request 0x965c0: user id at +0xc, templates at +0x10c, length at +0x9610c, store path at +0x96559) and
 * identify_do with a touch. Everything logged. */
#include <stdarg.h>
#include "q2qfp_key.h"
#include "q2qfp_gk.h"
static void PLog(const char *fmt, ...)
{
    va_list a;
    va_start(a, fmt);
    vprintf(fmt, a);
    va_end(a);
    printf("\n");
}
#define STOREPATH "/data/vendor/biometrics/fp/User_0"
#define USERID "0"

/* Mint a Gatekeeper HAT and deliver it to securefp (cmd 13), so enrollment can produce a template. Needs the key
 * chain already run on fp. The handle is cached in ProgramData\q2qfp\gk_handle.bin. Returns 0 if the HAT was
 * delivered (hat_op err 0); logs every step. No finger involved. */
static DWORD MintHat(Q2QFP_TA *fp)
{
    static BYTE handle[256], hat[128];
    DWORD hlen = sizeof(handle), hatlen = sizeof(hat), r;
    ULONGLONG chal = 0;
    FILE *f;
    r = GkEnroll(NULL, 0, handle, &hlen, PLog);
    if (r) { PLog("mkhat: GkEnroll failed %lu", r); return r; }
    f = fopen("C:/ProgramData/q2qfp/gk_handle.bin", "wb");
    if (f) { fwrite(handle, 1, hlen, f); fclose(f); }
    /* fpr4: hat_op compares with the PRE-ENROLL challenge (control cmd 12, op 0x2b), not cmd 19 (status 0x3d) */
    r = FpPreEnroll(fp, &chal, PLog);
    if (r || !chal) { PLog("mkhat: pre-enroll failed %lu", r); return r ? r : 31; }
    hatlen = sizeof(hat);
    r = GkVerify(chal, handle, hlen, NULL, 0, hat, &hatlen, PLog);
    if (r) { PLog("mkhat: GkVerify failed %lu", r); return r; }
    PLog("mkhat: HAT %lu bytes (expected 69/0x45)", hatlen);
    r = FpHatOp(fp, hat, hatlen, PLog);
    PLog("mkhat: hat_op result %lu", r);
    return r;
}

static BOOL WaitIrq(HANDLE dev, ULONGLONG t0, ULONGLONG tEnd)
{
    Q2QFP_STATE s;
    ULONG last = 0xFFFFFFFF;
    while (GetTickCount64() < tEnd) {
        if (FpState(dev, &s)) {
            if (s.Irq != last) { printf("[t+%llu ms] irq %lu\n", GetTickCount64() - t0, s.Irq); last = s.Irq; }
            if (s.Irq == 1) return TRUE;
        }
        Sleep(5);
    }
    return FALSE;
}

static void EnrollInit(BYTE *req)
{
    ZeroMemory(req, 0x180);
    *(ULONG *)(req + 8) = 1;
    memcpy(req + 0xc, USERID, sizeof(USERID) - 1);
    *(ULONG *)(req + 0x10c) = 1;   /* bio_idx -> ctx+0x198; encode_each_templ_ver3 wants 1..4, 0 = "bioIndex is invalid" -> 0x33 at 100 % (fpg9) */
    *(ULONG *)(req + 0x110) = 7;
    memcpy(req + 0x114, STOREPATH, sizeof(STOREPATH) - 1);
    Call("enroll_init", TA_ENROLL_INIT, 0x180, 0x40, req, NULL);
}

static int Full(int argc, char **argv)
{
    DWORD esecs = (DWORD)atoi(argv[2]), isecs = argc > 3 ? (DWORD)atoi(argv[3]) : 30;
    HANDLE dev = OpenFpDevice();
    BYTE *req = Buf(0x96800), *tmpl = Buf(0x96000);
    DWORD tlen = 0, e, calls = 0;
    ULONG st = 0, type = 0, op;
    ULONGLONG t0 = GetTickCount64(), tEnd;
    if (dev != INVALID_HANDLE_VALUE) { ULONG on = 1; DWORD got = 0; DeviceIoControl(dev, Q2QFP_IOCTL_POWER, &on, sizeof(on), NULL, 0, &got, NULL); }
    e = TaTypeCheck(&Ta, 7, &st, &type);
    printf("type_check err %lu status 0x%lx result 0x%lx\n", e, st, type);
    ZeroMemory(req, 0xa040);
    *(ULONG *)(req + 8) = 2;
    Call("prepare", TA_PREPARE, 0xa040, 0xa040, req, NULL);
    FpKeyChain(&Ta, type, PLog);
    printf("---- HAT (Gatekeeper) ----\n");
    MintHat(&Ta);
    printf("---- enroll ----\n");
    EnrollInit(req);
    op = 1;
    tEnd = GetTickCount64() + esecs * 1000ull;
    while (GetTickCount64() < tEnd && calls < 400) {
        BYTE *r = NULL;
        ULONG ret, pct;
        ZeroMemory(req, 0x40);
        *(ULONG *)(req + 8) = op;
        e = Call("enroll_do", TA_ENROLL_DO, 0x40, 0xa0040, req, &r);
        calls++;
        if (e || !r) break;
        op = *(ULONG *)r; ret = *(ULONG *)(r + 4); pct = *(ULONG *)(r + 0x10);
        if (op == 0) {
            tlen = *(ULONG *)(r + 0x9601c);
            printf("[t+%llu ms] sample: ret 0x%lx percent %lu w14 %lu w18 %lu w8 0x%lx wc 0x%lx tlen %lu\n", GetTickCount64() - t0, ret, pct,
                   *(ULONG *)(r + 0x14), *(ULONG *)(r + 0x18), *(ULONG *)(r + 8), *(ULONG *)(r + 0xc), tlen);
            if (pct >= 100) {
                if (tlen && tlen <= 0x96000) { memcpy(tmpl, r + 0x1c, tlen); { FILE *f = fopen("templ.bin", "wb"); if (f) { fwrite(tmpl, 1, tlen, f); fclose(f); } } }
                VirtualFree(r, 0, MEM_RELEASE);
                break;
            }
            VirtualFree(r, 0, MEM_RELEASE);
            ZeroMemory(req, 0x40);
            Call("cancel(rearm)", TA_CANCEL, 0x40, 0x40, req, NULL);
            EnrollInit(req);
            op = 1;
            continue;
        }
        VirtualFree(r, 0, MEM_RELEASE);
        if (op == 4) {
            if (!WaitIrq(dev, t0, tEnd)) { printf("enroll: no touch before the deadline\n"); break; }
        } else Sleep(op == 3 ? 200 : 10);
    }
    ZeroMemory(req, 0x40);
    *(ULONG *)(req + 8) = 1;
    {
        BYTE *r = NULL;
        Call("enroll_final", TA_ENROLL_FINAL, 0x40, 0xa040, req, &r);
        if (r) { Words("enroll_final rsp", r, 0, 0x20); printf("enroll_final data len %lu\n", *(ULONG *)(r + 0x14)); VirtualFree(r, 0, MEM_RELEASE); }
    }
    printf("template len %lu\n", tlen);
    /* identify */
    FpKeyChain(&Ta, type, PLog);
    ZeroMemory(req, 0x965c0);
    *(ULONG *)(req + 4) = 0;
    *(ULONG *)(req + 8) = 1;
    memcpy(req + 0xc, USERID, sizeof(USERID) - 1);
    if (tlen && tlen <= 0x96000) { memcpy(req + 0x10c, tmpl, tlen); *(ULONG *)(req + 0x9610c) = tlen; }
    memcpy(req + 0x96559, STOREPATH, sizeof(STOREPATH) - 1);
    {
        BYTE *r = NULL;
        Call("identify_init", TA_IDENTIFY_INIT, 0x965c0, 0x1c0, req, &r);
        if (r) VirtualFree(r, 0, MEM_RELEASE);
    }
    op = 1; calls = 0;
    tEnd = GetTickCount64() + isecs * 1000ull;
    while (GetTickCount64() < tEnd && calls < 60) {
        BYTE *r = NULL;
        ZeroMemory(req, 0x40);
        *(ULONG *)(req + 8) = op;
        e = Call("identify_do", TA_IDENTIFY_DO, 0x40, 0xa00c0, req, &r);
        calls++;
        if (e || !r) break;
        op = *(ULONG *)r;
        if (op == 0) {
            Words("identify result", r, 0, 0x40);
            printf("identify: ret 0x%lx w8 0x%lx wc 0x%lx w10 0x%lx w14 0x%lx upd_len %lu\n", *(ULONG *)(r + 4), *(ULONG *)(r + 8), *(ULONG *)(r + 0xc),
                   *(ULONG *)(r + 0x10), *(ULONG *)(r + 0x14), *(ULONG *)(r + 0x96038));
            VirtualFree(r, 0, MEM_RELEASE);
            break;
        }
        VirtualFree(r, 0, MEM_RELEASE);
        if (op == 4) { if (!WaitIrq(dev, t0, tEnd)) { printf("identify: no touch before the deadline\n"); break; } }
        else Sleep(op == 3 ? 200 : 10);
    }
    ZeroMemory(req, 0x40);
    Call("cancel", TA_CANCEL, 0x40, 0x40, req, NULL);
    if (dev != INVALID_HANDLE_VALUE) CloseHandle(dev);
    return 0;
}

/* ---- 2026-12-09 night 'hv': the HwVault dependency of template sealing, no finger.
 * fpg10b: at 100 % securefp answers 0x47 = get_uniquekey -> HwVaultHal_deriveKey failed (qsee_open UID 0x89 + invoke op 2).
 * UID 0x89 is served by the Samsung TA 'hwvault' (NON-HLOS hwvault.mdt metadata 'n=hwvault;...;s=89'), which Windows did not load.
 * In hwvault, deriveKey needs the cached credential slot 0xb (get_cached_cred; 7 = 'credential is not cashed', which securefp maps
 * to 0x48). Slot 0xb is the HWVAULT ROT: HLOS command 0x271b GENERATE_HWVAULT_ROT (32 random bytes wrapped by the SPU, returned as
 * item 0x0200000f for the normal world to keep) and 0x271c SET_HWVAULT_ROT (that blob -> SPU unwrap -> cache). hwvault messages
 * (tz_process_command, read from the binary; own code): u32 cmd, u32 body length, items {u32 tag; tag>>24 == 1: u32 value,
 * == 2: u32 len + bytes}; the response has the same shape with item 0x01000001 = result (0 ok, 1000 = no handler) plus log items.
 * Probe without a finger: identify_init with a crafted 'FPV32000' v3 template reaches decode_each_templ_ver3 -> get_uniquekey
 * BEFORE any HMAC check, so its status tells deriveKey's outcome: 0x47 open/invoke failed, 0x48 no credential, anything else =
 * deriveKey passed (the fake template then fails its HMAC). */
static const GUID HvGuid = { 0x3c8e1f2b, 0x6d4a, 0x4b7e, { 0x8e, 0x19, 0x2a, 0x5f, 0x7c, 0x0d, 0x9b, 0x63 } };
#define HV_ROT_FILE "C:/ProgramData/q2qfp/hwvault_rot.bin"

static ULONG HvProbe(const char *tag)
{
    BYTE *req = Buf(0x965c0), *r = NULL, t[0xa6];
    ULONG st = 0xFFFFFFFF;
    ZeroMemory(t, sizeof(t));
    memcpy(t, "FPV32000", 8);
    t[8] = 0; t[9] = 0; t[10] = 0; t[11] = 0x9c;   /* BE template length = n + 0x9c (parse_template_structure_ver3) */
    /* t[12..15] = BE n = 0; the rest zero: 0x7c bytes of body, then the 0x20-byte HMAC that is never reached */
    ZeroMemory(req, 0x965c0);
    *(ULONG *)(req + 4) = 0;   /* chunk index 0 */
    *(ULONG *)(req + 8) = 1;
    memcpy(req + 0xc, USERID, sizeof(USERID) - 1);
    memcpy(req + 0x10c, t, sizeof(t));
    *(ULONG *)(req + 0x9610c) = sizeof(t);
    memcpy(req + 0x96559, STOREPATH, sizeof(STOREPATH) - 1);
    Call(tag, TA_IDENTIFY_INIT, 0x965c0, 0x1c0, req, &r);
    if (r) { st = *(ULONG *)(r + 4); VirtualFree(r, 0, MEM_RELEASE); }
    printf("%s: identify_init status 0x%lx -> %s\n", tag, st, st == 0x47 ? "deriveKey FAILED (open/invoke, 0x47)" :
           st == 0x48 ? "deriveKey: credential not cached (0x48)" : "deriveKey PASSED (fake template rejected later)");
    ZeroMemory(req, 0x40);
    Call("cancel", TA_CANCEL, 0x40, 0x40, req, NULL);
    VirtualFree(req, 0, MEM_RELEASE);
    return st;
}

/* one hwvault command; prints every response item; returns the result item (or 0xFFFFFFFF), copies item 0x0200000f out */
static ULONG HvCmd(Q2QFP_TA *hv, ULONG cmd, const BYTE *items, DWORD ilen, BYTE *rot, DWORD *rotLen)
{
    DWORD reqLen = (8 + ilen + 0x3f) & ~0x3fu, e, off, blen;
    BYTE *req = Buf(0x10000), *rsp = Buf(0xa000);
    ULONG ret = 0xFFFFFFFF;
    *(ULONG *)req = cmd;
    *(ULONG *)(req + 4) = ilen;
    if (ilen) memcpy(req + 8, items, ilen);
    e = TaSend(hv, req, reqLen, rsp, 0xa000);
    blen = *(ULONG *)(rsp + 4);
    printf("hv cmd 0x%lx: err %lu written %llu rsp cmd 0x%lx len %lu\n", cmd, e, hv->LastWritten, *(ULONG *)rsp, blen);
    if (e || blen > 0xa000 - 8) { VirtualFree(req, 0, MEM_RELEASE); VirtualFree(rsp, 0, MEM_RELEASE); return ret; }
    for (off = 8; off + 8 <= blen + 8;) {
        ULONG tag = *(ULONG *)(rsp + off), v = *(ULONG *)(rsp + off + 4);
        if ((tag >> 24) == 1) {
            printf("  item 0x%08lx int %lu (0x%lx)\n", tag, v, v);
            if (tag == 0x01000001) ret = v;
            off += 8;
        } else if ((tag >> 24) == 2) {
            DWORD i, pr = 1;
            if (off + 8 + v > blen + 8) { printf("  item 0x%08lx bytes %lu: truncated\n", tag, v); break; }
            for (i = 0; i < v; i++) { BYTE c = rsp[off + 8 + i]; if (c && (c < 0x20 || c > 0x7e) && c != '\n' && c != '\r') { pr = 0; break; } }
            if (pr) printf("  item 0x%08lx text: %.*s\n", tag, (int)v, (const char *)(rsp + off + 8));
            else { printf("  item 0x%08lx bytes %lu:", tag, v); for (i = 0; i < v && i < 96; i++) printf(" %02x", rsp[off + 8 + i]); printf("\n"); }
            if (tag == 0x0200000f && rot && rotLen && v <= *rotLen) { memcpy(rot, rsp + off + 8, v); *rotLen = v; }
            off += 8 + v;
        } else { printf("  unknown item tag 0x%08lx at %lu\n", tag, off); break; }
    }
    printf("hv cmd 0x%lx result %lu\n", cmd, ret);
    VirtualFree(req, 0, MEM_RELEASE);
    VirtualFree(rsp, 0, MEM_RELEASE);
    return ret;
}

static int Hv(int gen)
{
    Q2QFP_TA hv;
    ULONG st = 0, type = 0, r;
    BYTE *req = Buf(0xa040), rot[0x1000], items[0x1010];
    DWORD rotLen = 0, e;
    FILE *f;
    TaTypeCheck(&Ta, 7, &st, &type);
    printf("type 0x%lx\n", type);
    ZeroMemory(req, 0xa040);
    *(ULONG *)(req + 8) = 2;
    Call("prepare", TA_PREPARE, 0xa040, 0xa040, req, NULL);
    FpKeyChain(&Ta, type, PLog);
    printf("---- probe 1: hwvault not opened yet ----\n");
    HvProbe("probe1");
    e = TaOpenGuid(&hv, &HvGuid);
    printf("---- hwvault service open err %lu if=%lu ver=%lu.%lu ----\n", e, hv.InterfaceVersion, hv.Major, hv.Minor);
    if (e) return 1;
    HvCmd(&hv, 0x2710, NULL, 0, NULL, NULL);   /* HV_TZ_CMD_TEST: no handler, expect result 1000 = framing check */
    printf("---- probe 2: hwvault loaded, no ROT ----\n");
    HvProbe("probe2");
    if (!gen) {
        /* 2026-12-09: GENERATE/SET go through keymaster64 SB_WRAP/SB_UNWRAP, whose dispatcher first runs open_storage_platform
         * (RPMB device init + open of the KM/GK partitions, qsee_stor_add_partition only if the open fails). Gated off until
         * that step is cleared: this mode stops after probe 2. */
        printf("---- hv nogen: GENERATE/SET ROT skipped (SB_WRAP/UNWRAP storage step not cleared) ----\n");
        TaClose(&hv);
        VirtualFree(req, 0, MEM_RELEASE);
        return 0;
    }
    f = fopen(HV_ROT_FILE, "rb");
    if (f) { rotLen = (DWORD)fread(rot, 1, sizeof(rot), f); fclose(f); printf("ROT blob from %s: %lu bytes\n", HV_ROT_FILE, rotLen); }
    if (!rotLen) {
        rotLen = sizeof(rot);
        r = HvCmd(&hv, 0x271b, NULL, 0, rot, &rotLen);   /* GENERATE_HWVAULT_ROT */
        if (r || rotLen == sizeof(rot) || !rotLen) { printf("generate ROT failed (result %lu)\n", r); rotLen = 0; }
        else {
            f = fopen(HV_ROT_FILE, "wb");
            if (f) { fwrite(rot, 1, rotLen, f); fclose(f); printf("ROT blob (%lu bytes, SPU-wrapped) saved to %s\n", rotLen, HV_ROT_FILE); }
            else printf("ROT blob NOT saved (fopen failed)\n");
        }
    }
    if (rotLen) {
        *(ULONG *)items = 0x0200000f;
        *(ULONG *)(items + 4) = rotLen;
        memcpy(items + 8, rot, rotLen);
        r = HvCmd(&hv, 0x271c, items, 8 + rotLen, NULL, NULL);   /* SET_HWVAULT_ROT -> cached credential slot 0xb */
        printf("set ROT result %lu\n", r);
        printf("---- probe 3: ROT set ----\n");
        HvProbe("probe3");
    }
    TaClose(&hv);
    VirtualFree(req, 0, MEM_RELEASE);
    return 0;
}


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

static int KmConfigure(ULONG osv, ULONG ospl, ULONG vpl)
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

static int KmInit(ULONG osv, ULONG ospl, ULONG vpl)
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

static int HvRestoreOne(Q2QFP_TA *hv, BYTE idx, int persistent)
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

static int EseCmd(int argc, char **argv)
{
    DWORD e = EseOpen();
    printf("ese device open err %lu\n", e);
    if (e) return 1;
    if (!strcmp(argv[1], "eseprobe")) {
        EseCrumb("eseprobe-begin");
        printf("eseprobe: %s\n", EseProbe() ? "OK" : "FAILED");
        EseCrumb("eseprobe-end");
    } else if (!strcmp(argv[1], "eseopen")) {
        BYTE nonce[32];
        BOOL ok = EseOpenNvm(nonce);
        SecureZeroMemory(nonce, sizeof(nonce));
        printf("eseopen: %s\n", ok ? "OK (nonce received, not shown)" : "FAILED");
    } else {
        /* hvrestore [list]: default "0p,1p,11" */
        Q2QFP_TA hv;
        const char *list = argc > 2 ? argv[2] : "0p,1p,11";
        e = TaOpenGuid(&hv, &HvGuid);
        printf("hwvault service open err %lu\n", e);
        if (!e) {
            const char *c = list;
            while (*c) {
                unsigned idx = 0; int persistent;
                while (*c >= '0' && *c <= '9') idx = idx * 10 + (unsigned)(*c++ - '0');
                persistent = *c == 'p';
                if (persistent) c++;
                if (idx > 255 || !HvRestoreOne(&hv, (BYTE)idx, persistent)) { printf("hvrestore: stopping at credential %u\n", idx); break; }
                if (*c == ',') c++; else break;
            }
            TaClose(&hv);
        }
    }
    EseClose();
    return 0;
}

int main(int argc, char **argv)
{
    DWORD e;
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) { printf("usage: see source\n"); return 2; }
    e = TaOpen(&Ta);
    printf("open: err=%lu if=%lu ver=%lu.%lu\n", e, Ta.InterfaceVersion, Ta.Major, Ta.Minor);
    if (e) return 1;
    if (!strcmp(argv[1], "tc") && argc > 2) {
        ULONG st = 0, res = 0;
        e = TaTypeCheck(&Ta, strtoul(argv[2], NULL, 0), &st, &res);
        printf("type_check(%s): err=%lu written=%llu status=0x%lx result=0x%lx\n", argv[2], e, Ta.LastWritten, st, res);
    } else if (!strcmp(argv[1], "full") && argc > 2) {
        Full(argc, argv);
    } else if (!strcmp(argv[1], "hv")) {
        Hv(1);
    } else if (!strcmp(argv[1], "eseopen") || !strcmp(argv[1], "hvrestore") || !strcmp(argv[1], "eseprobe")) {
        EseCmd(argc, argv);
    } else if (!strcmp(argv[1], "hvnogen")) {
        Hv(0);
    } else if (!strcmp(argv[1], "kminit") && argc > 4) {
        KmInit(strtoul(argv[2], NULL, 0), strtoul(argv[3], NULL, 0), strtoul(argv[4], NULL, 0));
    } else if (!strcmp(argv[1], "kmcfg") && argc > 4) {
        KmConfigure(strtoul(argv[2], NULL, 0), strtoul(argv[3], NULL, 0), strtoul(argv[4], NULL, 0));
    } else if (!strcmp(argv[1], "getk")) {
        ULONG st = 0, type = 0;
        TaTypeCheck(&Ta, 7, &st, &type);
        printf("type 0x%lx\n", type);
        FpKeyChain(&Ta, type, PLog);
    } else if (!strcmp(argv[1], "gk")) {
        /* Gatekeeper HAT path only, no finger: key chain + GK enroll/verify + hat_op. Validates the ASN.1 against
         * the live skeymast without spending a touch trial. */
        ULONG st = 0, type = 0;
        BYTE *req = Buf(0xa040);
        TaTypeCheck(&Ta, 7, &st, &type);
        printf("type 0x%lx\n", type);
        ZeroMemory(req, 0xa040);
        *(ULONG *)(req + 8) = 2;
        Call("prepare", TA_PREPARE, 0xa040, 0xa040, req, NULL);
        FpKeyChain(&Ta, type, PLog);
        MintHat(&Ta);
    } else if (!strcmp(argv[1], "touch") && argc > 4) {
        Touch(argc, argv);
    } else if (!strcmp(argv[1], "raw") && argc > 4) {
        DWORD reqLen = strtoul(argv[3], NULL, 0), rspLen = strtoul(argv[4], NULL, 0);
        BYTE *req = Buf(reqLen);
        int i;
        for (i = 5; i < argc && (DWORD)(4 * (i - 4)) + 4 <= reqLen; i++) ((ULONG *)req)[i - 4] = strtoul(argv[i], NULL, 16);
        Call("raw", strtoul(argv[2], NULL, 0), reqLen, rspLen, req, NULL);
    } else if (!strcmp(argv[1], "prepare") && argc > 2) {
        BYTE *req = Buf(0xa040), *rsp = NULL;
        *(ULONG *)(req + 8) = strtoul(argv[2], NULL, 0);
        if (argc > 3 && strcmp(argv[3], "-")) {
            FILE *f = fopen(argv[3], "rb");
            if (f) { DWORD n = (DWORD)fread(req + 0xc, 1, 0xa000, f); fclose(f); *(ULONG *)(req + 0xa00c) = n; printf("prepare in %lu bytes\n", n); }
        }
        Call("prepare", TA_PREPARE, 0xa040, 0xa040, req, &rsp);
        {
            DWORD n = *(ULONG *)(rsp + 0xa00c);
            printf("prepare out data_len=%lu param=0x%lx\n", n, *(ULONG *)(rsp + 8));
            if (argc > 4 && n <= 0xa000) { FILE *f = fopen(argv[4], "wb"); if (f) { fwrite(rsp + 0xc, 1, n, f); fclose(f); } }
        }
    } else if (!strcmp(argv[1], "enroll-probe") || !strcmp(argv[1], "ident-probe")) {
        int enroll = argv[1][0] == 'e', i, n = argc > 2 ? atoi(argv[2]) : 3;
        BYTE *req = Buf(enroll ? 0x180 : 0x96780), *cmd40 = Buf(0x40);
        Call(enroll ? "enroll_init" : "identify_init", enroll ? TA_ENROLL_INIT : TA_IDENTIFY_INIT, enroll ? 0x180 : 0x96780, enroll ? 0x40 : 0x1c0, req, NULL);
        ULONG op = 1;
        for (i = 0; i < n; i++) {
            BYTE *rsp = NULL;
            ZeroMemory(cmd40, 0x40);
            *(ULONG *)(cmd40 + 8) = op;      /* the HAL passes the returned opcode back */
            Call(enroll ? "enroll_do" : "identify_do", enroll ? TA_ENROLL_DO : TA_IDENTIFY_DO, 0x40, enroll ? 0xa0040 : 0xa00c0, cmd40, &rsp);
            op = rsp && *(ULONG *)rsp ? *(ULONG *)rsp : 1;
            if (rsp) VirtualFree(rsp, 0, MEM_RELEASE);
            Sleep(200);
        }
        ZeroMemory(cmd40, 0x40);
        Call("cancel", TA_CANCEL, 0x40, 0x40, cmd40, NULL);
    } else {
        printf("bad arguments\n");
    }
    TaClose(&Ta);
    return 0;
}
