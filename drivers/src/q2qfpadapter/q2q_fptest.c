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
#include <objbase.h>
#include "q2qfp_ese.h"
#include "q2qfp_secure.h"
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

/* 2026-12-12 (finger test with the credentials restored): on-screen notice for the operator in every interactive session
 * (msg.exe * from SYSTEM, not waited for) plus a timestamped line in the output. */
static void Notify(ULONGLONG t0, const char *text)
{
    char cmd[512];
    STARTUPINFOA si;
    PROCESS_INFORMATION pi;
    printf("[t+%llu ms] NOTICE: %s\n", GetTickCount64() - t0, text);
    fflush(stdout);
    _snprintf(cmd, sizeof(cmd) - 1, "msg.exe * /TIME:60 \"%s\"", text);
    cmd[sizeof(cmd) - 1] = 0;
    ZeroMemory(&si, sizeof(si)); si.cb = sizeof(si);
    if (CreateProcessA(NULL, cmd, NULL, NULL, FALSE, CREATE_NO_WINDOW, NULL, NULL, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
}

/* full <enroll s> [identify s] [rounds]: enroll to 100 % (template kept), enroll_final, then `rounds` identifications with
 * their own window each (2026-12-12: round 1 = the same finger, round 2 = another finger), each announced with Notify. */
static int Full(int argc, char **argv)
{
    DWORD esecs = (DWORD)atoi(argv[2]), isecs = argc > 3 ? (DWORD)atoi(argv[3]) : 30, rounds = argc > 4 ? (DWORD)atoi(argv[4]) : 1, rd;
    DWORD retries = 0;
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
    Notify(t0, "HUELLA: INSCRIPCION. Apoya y levanta el MISMO dedo en el boton de encendido, muchas veces, hasta el 100 %.");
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
                Notify(t0, "HUELLA: inscripcion al 100 %. Levanta el dedo y espera.");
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
    for (rd = 1; rd <= rounds && tlen; rd++) {
    printf("---- identify round %lu ----\n", rd);
    {
        /* argv[5] "otherfirst" (2026-12-12, rejection test): round 1 = another finger, round 2 = the enrolled one. Each round
         * starts 4 s after its notice, so a finger still resting from the previous step is not captured (sp12/sp12b: an IRQ
         * 330 ms after the notice). */
        BOOL otherFirst = argc > 5 && !strcmp(argv[5], "otherfirst");
        BOOL same = otherFirst ? rd != 1 : rd == 1;
        Notify(t0, rd > 2 ? "HUELLA: verificacion. Pon el dedo." :
                   same ? "HUELLA: VERIFICACION con el MISMO dedo inscrito. Levanta el dedo y, en 4 s, apoyalo." :
                          "HUELLA: VERIFICACION con OTRO dedo (NO inscrito). Levanta el dedo y, en 4 s, apoya el otro.");
        printf("round %lu expects: %s finger\n", rd, same ? "the ENROLLED" : "ANOTHER (not enrolled)");
        Sleep(4000);
    }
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
    op = 1; calls = 0; retries = 0;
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
            ULONG iret = *(ULONG *)(r + 4);
            Words("identify result", r, 0, 0x40);
            printf("identify: ret 0x%lx w8 0x%lx wc 0x%lx w10 0x%lx w14 0x%lx upd_len %lu\n", iret, *(ULONG *)(r + 8), *(ULONG *)(r + 0xc),
                   *(ULONG *)(r + 0x10), *(ULONG *)(r + 0x14), *(ULONG *)(r + 0x96038));
            /* decision as the HAL / the adapter: status 0 and matched index (+0x14) == the enrolled TA index (1) */
            printf("identify VERDICT: %s (status 0x%lx, score %lu, matched index %lu)\n",
                   iret == 0 && *(ULONG *)(r + 0x14) == 1 ? "MATCH" : iret == 0x20 ? "NO MATCH" : iret == 0x27 ? "BAD CAPTURE" : "OTHER",
                   iret, *(ULONG *)(r + 0x10), *(ULONG *)(r + 0x14));
            VirtualFree(r, 0, MEM_RELEASE);
            /* 2026-12-12 (sp12): 0x27 / wc 0x88000000 is the same answer the enrollment gets between samples (capture not usable,
             * e.g. finger still on the sensor from the previous step); like the enrollment re-arm: cancel, wait for a new touch,
             * try again while the window lasts. Any other answer ends the round. */
            if (iret == 0x27 && GetTickCount64() + 3000 < tEnd) {
                if (++retries == 1) Notify(t0, "HUELLA: levanta el dedo y vuelve a apoyarlo.");
                ZeroMemory(req, 0x40);
                Call("cancel(rearm)", TA_CANCEL, 0x40, 0x40, req, NULL);
                Sleep(700);
                FpKeyChain(&Ta, type, PLog);
                ZeroMemory(req, 0x965c0);
                *(ULONG *)(req + 4) = 0;
                *(ULONG *)(req + 8) = 1;
                memcpy(req + 0xc, USERID, sizeof(USERID) - 1);
                memcpy(req + 0x10c, tmpl, tlen); *(ULONG *)(req + 0x9610c) = tlen;
                memcpy(req + 0x96559, STOREPATH, sizeof(STOREPATH) - 1);
                {
                    BYTE *r2 = NULL;
                    Call("identify_init(retry)", TA_IDENTIFY_INIT, 0x965c0, 0x1c0, req, &r2);
                    if (r2) VirtualFree(r2, 0, MEM_RELEASE);
                }
                op = 1;
                continue;
            }
            break;
        }
        VirtualFree(r, 0, MEM_RELEASE);
        if (op == 4) { if (!WaitIrq(dev, t0, tEnd)) { printf("identify: no touch before the deadline\n"); break; } }
        else Sleep(op == 3 ? 200 : 10);
    }
    ZeroMemory(req, 0x40);
    Call("cancel", TA_CANCEL, 0x40, 0x40, req, NULL);
    Sleep(3000);
    }
    Notify(t0, "HUELLA: prueba terminada. Gracias.");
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
        /* 2026-12-09 spu: GENERATE/SET go through keymaster64 SB_WRAP/SB_UNWRAP, whose dispatcher first runs open_storage_platform
         * (RPMB device init + open of the KM/GK partitions, qsee_stor_add_partition only if the open fails). Gated off until the
         * coordinator clears that step: this mode stops after probe 2. */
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


/* keymaster64 start-up and HwVault restore: q2qfp_secure.c (shared with the WinBio adapter since 2026-12-12) */

/* ---- 2026-12-12 'spssinst' (sp13): creates the root device Root\Q2qSpss and installs q2qspss.inf on it (devcon-style:
 * SetupDiCreateDeviceInfo + DIF_REGISTERDEVICE + UpdateDriverForPlugAndPlayDevices), or removes every Root\Q2qSpss device.
 * usage: spssinst install <full path of q2qspss.inf> | spssinst remove
 * 2026-12-13: install is idempotent: with a Root\Q2qSpss device already there it only updates its driver. */
#include <newdev.h>
static const GUID SysClass = { 0x4d36e97d, 0xe325, 0x11ce, { 0xbf, 0xc1, 0x08, 0x00, 0x2b, 0xe1, 0x03, 0x18 } };
static DWORD SpssCount(VOID)
{
    HDEVINFO h = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES);
    SP_DEVINFO_DATA d;
    DWORD i, n = 0;
    if (h == INVALID_HANDLE_VALUE) return 0;
    for (i = 0, d.cbSize = sizeof(d); SetupDiEnumDeviceInfo(h, i, &d); i++) {
        WCHAR ids[512]; DWORD type, got = 0;
        ZeroMemory(ids, sizeof(ids));
        if (SetupDiGetDeviceRegistryPropertyW(h, &d, SPDRP_HARDWAREID, &type, (BYTE *)ids, sizeof(ids) - 4, &got) && !_wcsicmp(ids, L"Root\\Q2qSpss")) n++;
    }
    SetupDiDestroyDeviceInfoList(h);
    return n;
}

static int SpssInst(int argc, char **argv)
{
    WCHAR inf[MAX_PATH];
    HDEVINFO h;
    SP_DEVINFO_DATA d;
    BOOL reboot = FALSE;
    DWORD i, n = 0;
    static const WCHAR hwid[] = L"Root\\Q2qSpss\0";
    if (argc > 3 && !strcmp(argv[2], "install")) {
        MultiByteToWideChar(CP_ACP, 0, argv[3], -1, inf, MAX_PATH);
        n = SpssCount();
        if (n) { printf("spssinst: %lu Root\\Q2qSpss device(s) already present: driver update only\n", n); goto update; }
        h = SetupDiCreateDeviceInfoList(&SysClass, NULL);
        if (h == INVALID_HANDLE_VALUE) { printf("spssinst: list %lu\n", GetLastError()); return 1; }
        d.cbSize = sizeof(d);
        if (!SetupDiCreateDeviceInfoW(h, L"System", &SysClass, NULL, NULL, DICD_GENERATE_ID, &d) ||
            !SetupDiSetDeviceRegistryPropertyW(h, &d, SPDRP_HARDWAREID, (const BYTE *)hwid, sizeof(hwid)) ||
            !SetupDiCallClassInstaller(DIF_REGISTERDEVICE, h, &d)) {
            printf("spssinst: create/register %lu\n", GetLastError()); SetupDiDestroyDeviceInfoList(h); return 1;
        }
        SetupDiDestroyDeviceInfoList(h);
update:
        if (!UpdateDriverForPlugAndPlayDevicesW(NULL, L"Root\\Q2qSpss", inf, INSTALLFLAG_FORCE, &reboot)) {
            printf("spssinst: UpdateDriverForPlugAndPlayDevices %lu\n", GetLastError()); return 1;
        }
        printf("spssinst: installed (reboot needed %d)\n", reboot);
        return 0;
    }
    if (argc > 2 && !strcmp(argv[2], "remove")) {
        h = SetupDiGetClassDevsW(NULL, NULL, NULL, DIGCF_ALLCLASSES);
        if (h == INVALID_HANDLE_VALUE) return 1;
        for (i = 0, d.cbSize = sizeof(d); SetupDiEnumDeviceInfo(h, i, &d); i++) {
            WCHAR ids[512]; DWORD type, got = 0;
            ZeroMemory(ids, sizeof(ids));
            if (!SetupDiGetDeviceRegistryPropertyW(h, &d, SPDRP_HARDWAREID, &type, (BYTE *)ids, sizeof(ids) - 4, &got)) continue;
            if (_wcsicmp(ids, L"Root\\Q2qSpss")) continue;
            printf("spssinst: remove device %lu: %s\n", i, SetupDiCallClassInstaller(DIF_REMOVE, h, &d) ? "ok" : "FAILED");
            n++;
        }
        SetupDiDestroyDeviceInfoList(h);
        printf("spssinst: %lu device(s) removed\n", n);
        return 0;
    }
    printf("usage: spssinst install <inf> | spssinst remove\n");
    return 2;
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
    if (!strcmp(argv[1], "spssinst")) return SpssInst(argc, argv);     /* no TA needed */
    if (!strcmp(argv[1], "taquery") && argc > 2) {                    /* 2026-12-13: open + IOCTL_TR_SERVICE_QUERY only, no TA command */
        GUID g;
        WCHAR w[64];
        Q2QFP_TA q;
        MultiByteToWideChar(CP_ACP, 0, argv[2], -1, w, 64);
        if (IIDFromString(w, &g) != S_OK) { printf("taquery: bad GUID\n"); return 2; }
        e = TaOpenGuid(&q, &g);
        printf("taquery %s: open err %lu if=%lu ver=%lu.%lu (no command sent)\n", argv[2], e, q.InterfaceVersion, q.Major, q.Minor);
        if (!e) TaClose(&q);
        return e ? 1 : 0;
    }
    if (!strcmp(argv[1], "secure")) {                                  /* the adapter's start-up path (2026-12-12) */
        DWORD r = SecureStartupWait(argc > 2 ? (DWORD)atoi(argv[2]) : 120);
        printf("secure: %lu\n", r);
        return r ? 1 : 0;
    }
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
