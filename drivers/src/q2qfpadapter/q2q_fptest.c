/* SPDX-License-Identifier: GPL-2.0-only
 * q2q_fptest (2026-12-07): bench client of the TA securefp for the trial hooks (SYSTEM).
 * usage:
 *   q2q_fptest tc TYPE                         type_check (cmd 16)
 *   q2q_fptest raw CMD REQLEN RSPLEN [W1 W2 ..] request = u32 CMD, then the given u32 words (hex) from offset 4
 *   q2q_fptest prepare PARAM [IN.bin] [OUT.bin]  cmd 1 with data (default none); response data saved to OUT.bin
 *   q2q_fptest enroll-probe N                  enroll_init (0x180 zeros + cmd), then up to N enroll_do, then cancel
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
