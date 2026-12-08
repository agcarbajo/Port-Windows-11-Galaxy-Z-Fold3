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
    r = FpGenerateChallenge(fp, &chal, PLog);
    if (r) { PLog("mkhat: challenge failed %lu", r); return r; }
    hatlen = sizeof(hat);
    r = GkVerify(chal, handle, hlen, NULL, 0, hat, &hatlen, PLog);
    if (r) { PLog("mkhat: GkVerify failed %lu", r); return r; }
    PLog("mkhat: HAT %lu bytes (expected 69/0x45)", hatlen);
    /* 2026-12-08 (fpr2): skeymast's share_key (0x203) and CreateAuthToken both use tz_get_key_ex(1), which takes the key
     * from StrongBox once GK has fetched it, else falls back to skeymast's own derived key. The chain run before GK exported
     * the fallback key (same blob every boot) and hat_op failed IntegrityCheckAuthToken (0x1c). Re-run the chain now, after
     * GK enroll/verify, so securefp gets the key the HAT was signed with. */
    PLog("mkhat: key chain again after GK (key from StrongBox now?)");
    FpKeyChain(fp, 6, PLog);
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
    *(ULONG *)(req + 0x10c) = 0;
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
