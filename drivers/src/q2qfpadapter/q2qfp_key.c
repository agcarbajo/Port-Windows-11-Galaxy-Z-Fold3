/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_key (2026-12-07 evening): the session key chain the Android HAL runs before every enroll / identify
 * (libbauthtzcommon BAuth_GetK_From_KM, read from the binary; own code):
 *   1. Samsung keymaster TA 'skeymast': cmd 0x203 "encap key for authhat": shared buffer {u32 0x203, u32 8, u32 0xa000 (max
 *      out), u32 -, "authhat\0" at +0x10, ...}, request 0x14080 bytes, response 0x40; the TA writes back IN the request
 *      buffer: +8 = blob length, +0xc = status, blob at +0xa010.
 *   2. 'authhat' TA cmd 1 (decap): request 0x400 {u32 1, blob at +4 (<= 0x3e8), u32 len at +0x3ec}, response 0x40 {u32 ret}.
 *   3. 'authhat' cmd 2 (encap for the sensor TA): request 0x40 {u32 2, u32 target (1 for sensor type 6)}, response 0x400
 *      {blob at +0, u32 len at +0x3e8, u32 ret at +0x3ec}.
 *   4. 'securefp' cmd 15 (decap key): request 0x440 {u32 15, blob at +4 (<= 0x400), u32 len at +0x404}, response 0xa040.
 * Without this the TA answers 0x33 at identify_init and when an enrollment reaches 100 % (user test 3, 2026-12-07). */
#include <windows.h>
#include <stdio.h>
#include "q2qfp_ta.h"
#include "q2qfp_key.h"

DEFINE_GUID_LOCAL(Q2Q_AUTHHAT_GUID, 0x5d1c2e3a, 0x8b47, 0x4f6e, 0x9a, 0x21, 0x6c, 0x0b, 0x3d, 0x7e, 0x8f, 0x41);
DEFINE_GUID_LOCAL(Q2Q_SKM_GUID, 0x7e2b4c1d, 0x3a58, 0x4d9f, 0xb6, 0xe2, 0x0f, 0x1a, 0x2c, 0x3b, 0x4d, 0x52);

static void Hex(Q2QFP_KEYLOG log, const char *tag, const BYTE *p, DWORD n)
{
    char s[400];
    int k = 0;
    DWORD i;
    for (i = 0; i + 4 <= n && k < (int)sizeof(s) - 12; i += 4) k += _snprintf_s(s + k, sizeof(s) - k, _TRUNCATE, " %08lx", *(const ULONG *)(p + i));
    s[k] = 0;
    log("%s:%s", tag, s);
}

DWORD FpKeyChain(Q2QFP_TA *fp, ULONG sensorType, Q2QFP_KEYLOG log)
{
    Q2QFP_TA skm, ah;
    BYTE *req = (BYTE *)VirtualAlloc(NULL, 0x20000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    BYTE *rsp = (BYTE *)VirtualAlloc(NULL, 0x20000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    BYTE blob[0x400];
    DWORD e, n, status, target;
    DWORD result = 1;
    if (!req || !rsp) return ERROR_OUTOFMEMORY;
    e = TaOpenGuid(&skm, &Q2Q_SKM_GUID);
    log("key: skeymast open err %lu", e);
    if (e) goto out;
    e = TaOpenGuid(&ah, &Q2Q_AUTHHAT_GUID);
    log("key: authhat open err %lu", e);
    if (e) { TaClose(&skm); goto out; }
    /* 1. skeymast encap for authhat */
    ZeroMemory(req, 0x14080);
    ZeroMemory(rsp, 0x40);
    *(ULONG *)(req + 0) = 0x203;
    *(ULONG *)(req + 4) = 8;
    *(ULONG *)(req + 8) = 0xa000;
    memcpy(req + 0x10, "authhat", 8);
    e = TaSend(&skm, req, 0x14080, rsp, 0x40);
    n = *(ULONG *)(req + 8);
    status = *(ULONG *)(req + 0xc);
    log("key: skm encap err %lu written %llu len %lu status 0x%lx", e, skm.LastWritten, n, status);
    Hex(log, "key: skm rsp", rsp, 0x40);
    Hex(log, "key: skm req@0", req, 0x20);
    Hex(log, "key: skm blob", req + 0xa010, 0x40);
    if (e || status || !n || n > 0x100) { result = 2; goto close; }
    memcpy(blob, req + 0xa010, n);
    /* 2. authhat decap */
    ZeroMemory(req, 0x400);
    ZeroMemory(rsp, 0x40);
    *(ULONG *)req = 1;
    memcpy(req + 4, blob, n);
    *(ULONG *)(req + 0x3ec) = n;
    e = TaSend(&ah, req, 0x400, rsp, 0x40);
    log("key: authhat decap err %lu ret 0x%lx", e, *(ULONG *)rsp);
    if (e || *(ULONG *)rsp) { result = 3; goto close; }
    /* 3. authhat encap for the sensor TA (HAL: 1 when the sensor type bit is in 0x2e2, 2 for type 3) */
    target = (sensorType <= 9 && ((1u << sensorType) & 0x2e2)) ? 1 : (sensorType == 3 ? 2 : 1);
    ZeroMemory(req, 0x40);
    ZeroMemory(rsp, 0x400);
    *(ULONG *)req = 2;
    *(ULONG *)(req + 4) = target;
    e = TaSend(&ah, req, 0x40, rsp, 0x400);
    n = *(ULONG *)(rsp + 0x3e8);
    log("key: authhat encap(target %lu) err %lu len %lu ret 0x%lx", target, e, n, *(ULONG *)(rsp + 0x3ec));
    if (e || *(ULONG *)(rsp + 0x3ec) || !n || n > 0x3e8) { result = 4; goto close; }
    memcpy(blob, rsp, n);
    /* 4. securefp decap */
    ZeroMemory(req, 0x440);
    ZeroMemory(rsp, 0xa040);
    *(ULONG *)req = 15;
    memcpy(req + 4, blob, n);
    *(ULONG *)(req + 0x404) = n;
    e = TaSend(fp, req, 0x440, rsp, 0xa040);
    log("key: securefp decap err %lu", e);
    Hex(log, "key: securefp decap rsp", rsp, 0x20);
    result = e ? 5 : (*(ULONG *)(rsp + 4) ? 6 : 0);
close:
    TaClose(&ah);
    TaClose(&skm);
out:
    VirtualFree(req, 0, MEM_RELEASE);
    VirtualFree(rsp, 0, MEM_RELEASE);
    log("key: chain result %lu", result);
    return result;
}
