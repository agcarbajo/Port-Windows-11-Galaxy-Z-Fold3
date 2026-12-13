/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_ese (2026-12-09, fingerprint front): user-mode client of the K250A embedded secure element through the own
 * raw-I2C driver q2qese.sys (device interface GUID_Q2QESE). Own implementation of ISO/IEC 7816-3 T=1 block framing as the
 * K250A uses it on I2C (observed contract, Samsung GPL driver read for the parameters only, no code copied):
 *   NAD host->SE 0x12, SE->host 0x21; prologue NAD PCB LEN, epilogue LRC (XOR of all previous bytes); INF <= 254;
 *   the response is polled byte by byte: 0x00 = not ready (wait 1.5 ms), 0x21 = start of the block; then PCB+LEN, then LEN+1.
 *   I-block PCB = N(S)<<6 | M<<5; R-block 0x80 | N(R)<<4 | err; S-block 0xC0 | type (WTX request 0xC3 -> response 0xE3).
 *   The first I-block after open/reset carries N(S) 0.
 * APDUs (SECURE_NVM restore, read-only on the applet; the user's Ubuntu port el721-qtee.c, BSD-3, for the sequence):
 *   CORE_OPEN 00 FC 00 00 00; SELECT 00 A4 04 00 10 'SECURE_NVM'+6x00; GET CHALLENGE 80 84 00 00 20;
 *   GET CREDENTIAL 80 CB P1(1 persistent / 0 ordinary) index 6D {signed request 77 B, request hash 32 B};
 *   GET RESPONSE 80|90 C0 00 00 Le while SW1 = 61.
 * Never PUT / DELETE / anything that changes the applet. No retry of an authenticated GET: the caller stops on the first failure.
 * Credentials, nonces, signed requests and hashes are never printed or stored.
 */
#include <windows.h>
#include <setupapi.h>
#include <stdio.h>
#include <string.h>
#include "q2qfp_ese.h"

static const GUID GUID_Q2QESE = { 0x6f2a9c41, 0x3b7d, 0x4e58, { 0x9a, 0x12, 0x5c, 0x8e, 0x0d, 0x4b, 0x71, 0xa3 } };
#define IOCTL_Q2QESE_WRITE CTL_CODE(0x8e5e, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_Q2QESE_READ  CTL_CODE(0x8e5e, 0x802, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define NAD_TX 0x12
#define NAD_RX 0x21
#define T1_MAX_INF 254

static HANDLE Ese = INVALID_HANDLE_VALUE;

/* 2026-12-09 (after es3b crashed with no surviving log): optional breadcrumb file given by the environment variable Q2Q_ESE_TRACE
 * (the hook points it at the FAT ESP). One line is written THROUGH to disk before every driver call, so the last line names the
 * call in progress when the system stopped. */
static HANDLE Trace = INVALID_HANDLE_VALUE;
static void Crumb(const char *what, DWORD n)
{
    char line[128];
    DWORD w;
    int len;
    if (Trace == INVALID_HANDLE_VALUE) {
        char path[512];
        if (!GetEnvironmentVariableA("Q2Q_ESE_TRACE", path, sizeof(path))) return;
        Trace = CreateFileA(path, FILE_APPEND_DATA, FILE_SHARE_READ, NULL, OPEN_ALWAYS, FILE_FLAG_WRITE_THROUGH, NULL);
        if (Trace == INVALID_HANDLE_VALUE) return;
    }
    len = _snprintf(line, sizeof(line), "t=%lu %s %lu\r\n", GetTickCount(), what, n);
    if (len > 0) { WriteFile(Trace, line, (DWORD)len, &w, NULL); FlushFileBuffers(Trace); }
}
void EseCrumb(const char *what) { Crumb(what, 0); }

static int NsTx;          /* N(S) of the next I-block we send */
static int NsRxExpected;  /* N(S) we expect in the next I-block from the SE */

static void SleepUs(DWORD us) { LARGE_INTEGER f, a, b; QueryPerformanceFrequency(&f); QueryPerformanceCounter(&a); do { QueryPerformanceCounter(&b); } while ((b.QuadPart - a.QuadPart) * 1000000 / f.QuadPart < us); }

DWORD EseOpen(void)
{
    HDEVINFO set = SetupDiGetClassDevsW(&GUID_Q2QESE, NULL, NULL, DIGCF_PRESENT | DIGCF_DEVICEINTERFACE);
    SP_DEVICE_INTERFACE_DATA ifd;
    BYTE buf[1024];
    PSP_DEVICE_INTERFACE_DETAIL_DATA_W det = (PSP_DEVICE_INTERFACE_DETAIL_DATA_W)buf;
    DWORD e = ERROR_NOT_FOUND;
    if (set == INVALID_HANDLE_VALUE) return GetLastError();
    ifd.cbSize = sizeof(ifd);
    if (SetupDiEnumDeviceInterfaces(set, NULL, &GUID_Q2QESE, 0, &ifd)) {
        det->cbSize = sizeof(*det);
        if (SetupDiGetDeviceInterfaceDetailW(set, &ifd, det, sizeof(buf), NULL, NULL)) {
            Crumb("open-device", 0);
            Ese = CreateFileW(det->DevicePath, GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_EXISTING, 0, NULL);
            e = Ese == INVALID_HANDLE_VALUE ? GetLastError() : ERROR_SUCCESS;
        } else e = GetLastError();
    } else e = GetLastError();
    SetupDiDestroyDeviceInfoList(set);
    NsTx = 0; NsRxExpected = 0;
    return e;
}

void EseClose(void) { if (Ese != INVALID_HANDLE_VALUE) CloseHandle(Ese); Ese = INVALID_HANDLE_VALUE; }
void EseResetProtocol(void) { NsTx = 0; NsRxExpected = 0; }

static BOOL RawWrite(const BYTE *p, DWORD n)
{
    DWORD r = 0;
    BOOL ok;
    Crumb("i2c-write", n);
    ok = DeviceIoControl(Ese, (DWORD)IOCTL_Q2QESE_WRITE, (LPVOID)p, n, NULL, 0, &r, NULL);
    if (!ok) printf("ese: i2c write %lu bytes failed, err %lu\n", n, GetLastError());
    return ok;
}

static BOOL RawRead(BYTE *p, DWORD n)
{
    DWORD r = 0;
    BOOL ok;
    Crumb("i2c-read", n);
    ok = DeviceIoControl(Ese, (DWORD)IOCTL_Q2QESE_READ, &n, sizeof(n), p, n, &r, NULL);
    if (!ok || r != n) { printf("ese: i2c read %lu bytes failed, ok %d got %lu err %lu\n", n, ok, r, ok ? 0 : GetLastError()); return FALSE; }
    return TRUE;
}

static BOOL SendBlock(BYTE pcb, const BYTE *inf, DWORD len)
{
    BYTE f[T1_MAX_INF + 4], lrc = 0;
    DWORD i;
    if (len > T1_MAX_INF) return FALSE;
    f[0] = NAD_TX; f[1] = pcb; f[2] = (BYTE)len;
    if (len) memcpy(f + 3, inf, len);
    for (i = 0; i < 3 + len; i++) lrc ^= f[i];
    f[3 + len] = lrc;
    return RawWrite(f, 4 + len);
}

/* one block from the SE; returns FALSE on transport/format/LRC errors (printed) */
static BOOL RecvBlock(BYTE *pcb, BYTE *inf, DWORD *len, DWORD pollMs)
{
    BYTE b, h[2], body[T1_MAX_INF + 1], lrc;
    DWORD i, polls = pollMs * 2 / 3 + 1;
    SleepUs(100);
    for (i = 0; i < polls; i++) {
        if (!RawRead(&b, 1)) return FALSE;
        if (b == NAD_RX) break;
        if (b != 0) { printf("ese: unexpected NAD 0x%02x\n", b); return FALSE; }
        SleepUs(1500);
    }
    if (i == polls) { printf("ese: no response after %lu polls\n", polls); return FALSE; }
    if (!RawRead(h, 2) || !RawRead(body, (DWORD)h[1] + 1)) return FALSE;
    lrc = NAD_RX ^ h[0] ^ h[1];
    for (i = 0; i < h[1]; i++) lrc ^= body[i];
    if (lrc != body[h[1]]) { printf("ese: LRC mismatch (pcb 0x%02x len %u)\n", h[0], h[1]); return FALSE; }
    *pcb = h[0]; *len = h[1];
    if (h[1]) memcpy(inf, body, h[1]);
    return TRUE;
}

/* APDU exchange over T=1; rsp gets the full response including SW1 SW2. FALSE on any protocol error (no blind retry loop). */
BOOL EseTransceive(const BYTE *apdu, DWORD alen, BYTE *rsp, DWORD rcap, DWORD *rlen)
{
    DWORD off = 0, got = 0, len, guard;
    BYTE pcb, inf[T1_MAX_INF];
    *rlen = 0;
    /* send, chaining host -> SE */
    for (;;) {
        DWORD chunk = alen - off > T1_MAX_INF ? T1_MAX_INF : alen - off;
        BOOL more = off + chunk < alen;
        if (!SendBlock((BYTE)((NsTx << 6) | (more ? 0x20 : 0)), apdu + off, chunk)) return FALSE;
        NsTx ^= 1;
        off += chunk;
        if (!more) break;
        for (guard = 0;; guard++) {
            if (guard > 8 || !RecvBlock(&pcb, inf, &len, 300)) return FALSE;
            if ((pcb & 0xE0) == 0xC0 && (pcb & 0x1F) == 0x03) { if (!SendBlock(0xE3, inf, len)) return FALSE; continue; }   /* WTX */
            if ((pcb & 0xC0) == 0x80 && ((pcb >> 4) & 1) == NsTx && !(pcb & 0x0F)) break;   /* R(N(R)) acknowledges the chunk */
            printf("ese: unexpected block 0x%02x while chaining\n", pcb);
            return FALSE;
        }
    }
    /* receive, chaining SE -> host */
    for (guard = 0;; guard++) {
        if (guard > 64 || !RecvBlock(&pcb, inf, &len, 3000)) return FALSE;
        if ((pcb & 0xE0) == 0xC0) {
            if ((pcb & 0x1F) == 0x03) { if (!SendBlock(0xE3, inf, len)) return FALSE; continue; }   /* WTX request */
            printf("ese: unexpected S-block 0x%02x\n", pcb);
            return FALSE;
        }
        if ((pcb & 0xC0) == 0x80) { printf("ese: R-block 0x%02x instead of a response\n", pcb); return FALSE; }
        if (((pcb >> 6) & 1) != NsRxExpected) { printf("ese: I-block N(S) %d, expected %d\n", (pcb >> 6) & 1, NsRxExpected); return FALSE; }
        NsRxExpected ^= 1;
        if (got + len > rcap) { printf("ese: response larger than %lu\n", rcap); return FALSE; }
        memcpy(rsp + got, inf, len);
        got += len;
        if (!(pcb & 0x20)) break;
        if (!SendBlock((BYTE)(0x80 | (NsRxExpected << 4)), NULL, 0)) return FALSE;   /* R(N(R)) = next expected */
    }
    *rlen = got;
    return TRUE;
}

static BOOL Sw9000(const char *tag, const BYTE *r, DWORD n)
{
    BOOL ok = n >= 2 && r[n - 2] == 0x90 && r[n - 1] == 0x00;
    printf("ese: %s -> %lu bytes, SW %02X%02X%s\n", tag, n, n >= 2 ? r[n - 2] : 0, n >= 2 ? r[n - 1] : 0, ok ? "" : " (FAIL)");
    return ok;
}

/* CORE_OPEN, protocol reset, SELECT SECURE_NVM, GET CHALLENGE (32-byte nonce, kept in memory only) */
BOOL EseOpenNvm(BYTE nonce[32])
{
    static const BYTE core_open[] = { 0x00, 0xfc, 0x00, 0x00, 0x00 };
    static const BYTE select_snvm[] = { 0x00, 0xa4, 0x04, 0x00, 0x10, 'S', 'E', 'C', 'U', 'R', 'E', '_', 'N', 'V', 'M', 0, 0, 0, 0, 0, 0 };
    static const BYTE challenge[] = { 0x80, 0x84, 0x00, 0x00, 0x20 };
    BYTE r[300];
    DWORD n;
    static BOOL opened;   /* es7: reset the T=1 sequence only before the FIRST CORE_OPEN of this process; a later one (next
                           * credential) continues the sequence: credential 1 got R-block 0x92 after a reset here */
    if (opened) {
        /* es8: CORE_OPEN again in the same power cycle gives 6A81 and then SELECT gives 6A82 (Linux powers the SE off and on
         * for every credential; here pm8350c L3 stays on). The applet is still selected: only a fresh GET CHALLENGE. */
        if (!EseTransceive(challenge, sizeof(challenge), r, sizeof(r), &n) || n != 34 || !Sw9000("GET CHALLENGE (session kept)", r, n)) return FALSE;
        memcpy(nonce, r, 32);
        SecureZeroMemory(r, sizeof(r));
        return TRUE;
    }
    EseResetProtocol();
    opened = TRUE;
    if (!EseTransceive(core_open, sizeof(core_open), r, sizeof(r), &n)) return FALSE;
    /* 2026-12-09 es5: the first CORE_OPEN after power-up gives 9000; a second one in the same power cycle (next process) gives
     * 6A81 (function not supported in the current state = already open). Accept only that SW; SELECT must still give 9000. */
    if (n == 2 && r[0] == 0x6a && r[1] == 0x81) printf("ese: CORE_OPEN -> SW 6A81 (already open in this power cycle; accepted, sequence kept)\n");
    else if (!Sw9000("CORE_OPEN", r, n)) return FALSE;
    else EseResetProtocol();   /* es6: after 6A81 the SE keeps its T=1 sequence (SELECT with N(S)=0 got R-block 0x92) */
    Sleep(5);
    if (!EseTransceive(select_snvm, sizeof(select_snvm), r, sizeof(r), &n) || !Sw9000("SELECT SECURE_NVM", r, n)) return FALSE;
    if (!EseTransceive(challenge, sizeof(challenge), r, sizeof(r), &n) || n != 34 || !Sw9000("GET CHALLENGE", r, n)) return FALSE;
    memcpy(nonce, r, 32);
    SecureZeroMemory(r, sizeof(r));
    return TRUE;
}

/* authenticated GET of one credential; *clen = credential bytes (without the trailing 32-byte response hash) */
BOOL EseGetCredential(BYTE index, BOOL persistent, const BYTE signedReq[77], const BYTE reqHash[32],
                      BYTE *cred, DWORD ccap, DWORD *clen, BYTE respHash[32])
{
    BYTE apdu[114], r[300], *payload = (BYTE *)VirtualAlloc(NULL, ccap + 32, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD n, pl = 0;
    BYTE sw1, sw2;
    BOOL ok = FALSE;
    *clen = 0;
    if (!payload) return FALSE;
    apdu[0] = 0x80; apdu[1] = 0xcb; apdu[2] = persistent ? 1 : 0; apdu[3] = index; apdu[4] = 109;
    memcpy(apdu + 5, signedReq, 77);
    memcpy(apdu + 82, reqHash, 32);
    if (!EseTransceive(apdu, sizeof(apdu), r, sizeof(r), &n)) goto out;
    printf("ese: GET credential %u (P1=%d) -> %lu bytes, SW %02X%02X\n", index, persistent ? 1 : 0, n, n >= 2 ? r[n - 2] : 0, n >= 2 ? r[n - 1] : 0);
    if (n != 2 || r[0] != 0x61) goto out;
    sw1 = r[0]; sw2 = r[1];
    for (;;) {
        BYTE gr[5];
        gr[0] = sw2 ? 0x90 : 0x80; gr[1] = 0xc0; gr[2] = 0; gr[3] = 0; gr[4] = sw2;
        if (!EseTransceive(gr, sizeof(gr), r, sizeof(r), &n)) goto out;
        if (n < 2 || n - 2 > ccap + 32 - pl) { printf("ese: GET RESPONSE malformed (%lu bytes)\n", n); goto out; }
        memcpy(payload + pl, r, n - 2);
        pl += n - 2;
        sw1 = r[n - 2]; sw2 = r[n - 1];
        if (sw1 == 0x90 && sw2 == 0x00) break;
        if (sw1 != 0x61) { printf("ese: GET RESPONSE SW %02X%02X\n", sw1, sw2); goto out; }
    }
    if (pl < 32 || pl - 32 > ccap) { printf("ese: credential length %lu invalid\n", pl); goto out; }
    *clen = pl - 32;
    memcpy(cred, payload, *clen);
    memcpy(respHash, payload + *clen, 32);
    printf("ese: credential %u: %lu bytes + 32-byte response hash (contents not shown)\n", index, *clen);
    ok = TRUE;
out:
    SecureZeroMemory(apdu, sizeof(apdu));
    SecureZeroMemory(r, sizeof(r));
    SecureZeroMemory(payload, ccap + 32);
    VirtualFree(payload, 0, MEM_RELEASE);
    return ok;
}

/* stage 1 of the staged retry: ONE 1-byte read of the K250A (a poll: 0x00 = not ready / no frame, no APDU) */
BOOL EseProbe(void)
{
    BYTE b = 0xEE;
    BOOL ok = RawRead(&b, 1);
    printf("ese probe: 1-byte read ok=%d value 0x%02x\n", ok, b);
    return ok;
}
