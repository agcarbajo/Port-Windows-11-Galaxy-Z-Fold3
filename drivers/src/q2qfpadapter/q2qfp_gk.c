/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_gk (2026-12-08): see q2qfp_gk.h. Faithful port of gatekeeper.mdfpp.so's ASN.1 client (own code).
 *
 * KM_INDATA ::= SEQUENCE {
 *     ver     INTEGER,            -- constant 3
 *     km_ver  INTEGER,            -- constant 0x28 (40)
 *     cmd     INTEGER,            -- 0x201 enroll / 0x202 verify
 *     pid     INTEGER,            -- 0 (not enforced off-device)
 *     int0  [0] EXPLICIT INTEGER      OPTIONAL,   -- uid
 *     long0 [1] EXPLICIT INTEGER      OPTIONAL,   -- challenge (verify)
 *     long1 [2] EXPLICIT INTEGER      OPTIONAL,
 *     bin0  [3] EXPLICIT OCTET STRING OPTIONAL,   -- provided/current password
 *     bin1  [4] EXPLICIT OCTET STRING OPTIONAL,   -- desired password (enroll)
 *     bin2  [5] EXPLICIT OCTET STRING OPTIONAL,
 *     key   [6] EXPLICIT OCTET STRING OPTIONAL,   -- current/enrolled handle
 *     par   [8] EXPLICIT SET OF KM_PARAM OPTIONAL }  -- absent for GK
 * (field->struct-offset mapping and constants read from nwd_fill_INDATA / KM_INDATA ASN1_ITEM.)
 *
 * KM_OUTDATA ::= SEQUENCE { ver, cmd, pid, err INTEGER, int0 [0], long0 [1], bin0 [2] OCTET,
 *     bin1 [3] OCTET, par [4] SET OF, log [5] }.  The handle (enroll) / HAT (verify) comes back as an OCTET STRING.
 *
 * On skeymast: the Android client frames the request as [u64 length][DER] in the shared ION buffer. We send the
 * same through the QcTrEE SecureApp path (TaSend) and look for the KM_OUTDATA SEQUENCE in the response (and, as a
 * fallback, in the request buffer, since QcTrEE copies some replies back into the request). Everything is logged so
 * a single phone run shows which framing skeymast accepts.
 */
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include "q2qfp_ta.h"
#include "q2qfp_gk.h"

/* The adapter's own Gatekeeper password (its value is irrelevant as long as enroll and verify use the same one;
 * the HAT's integrity comes from the per-boot shared key, not from this secret). */
static const BYTE GK_PWD[32] = {
    0x71, 0x32, 0x71, 0x66, 0x70, 0x2d, 0x67, 0x6b, 0x2d, 0x70, 0x77, 0x64, 0x2d, 0x76, 0x31, 0x00,
    0x5a, 0x46, 0x6f, 0x6c, 0x64, 0x33, 0x2d, 0x57, 0x4f, 0x41, 0x2d, 0x32, 0x30, 0x32, 0x36, 0x0c };
/* A fresh gatekeeper user id of our own: NOT 0 and not a real Android user id (0, 10, 11, ...). Using 0 forced the TA
 * into the re-enroll path that verifies the OWNER's existing credential ("swd_verify_item: in->bin0 = (null)") - which
 * we must never touch. A fresh id makes enroll a clean first-enroll; its SID lives only inside the handle we keep. */
#define GK_UID 0x71713205u

/* ---- minimal DER writer (lengths < 0x10000) ---- */
typedef struct { BYTE *p; DWORD n, cap; } DER;

static void dput(DER *d, BYTE b) { if (d->n < d->cap) d->p[d->n] = b; d->n++; }
static void dbytes(DER *d, const BYTE *s, DWORD n) { DWORD i; for (i = 0; i < n; i++) dput(d, s[i]); }
static void dlen(DER *d, DWORD L)
{
    if (L < 0x80) dput(d, (BYTE)L);
    else if (L < 0x100) { dput(d, 0x81); dput(d, (BYTE)L); }
    else { dput(d, 0x82); dput(d, (BYTE)(L >> 8)); dput(d, (BYTE)L); }
}
/* INTEGER from an unsigned value, DER-minimal with a leading zero when the top bit is set. 2026-12-08: first started at 8,
 * so any value with a non-zero top byte (a real 64-bit challenge) was written as a zero-length INTEGER (fpr1: skeymast
 * 'in->long0 has invalid length 0'). */
static void dint(DER *d, ULONGLONG v)
{
    BYTE t[9];
    int i, first = 0;
    for (i = 0; i < 8; i++) t[i] = (BYTE)(v >> (56 - 8 * i));
    for (i = 0; i < 7 && t[i] == 0; i++) first = i + 1;
    dput(d, 0x02);
    if (t[first] & 0x80) { dlen(d, (DWORD)(8 - first + 1)); dput(d, 0); }
    else dlen(d, (DWORD)(8 - first));
    for (i = first; i < 8; i++) dput(d, t[i]);
}
/* EXPLICIT [tag] wrapping an already-encoded element held in a scratch DER. */
static void dexp_int(DER *d, int tag, ULONGLONG v)
{
    BYTE tmp[16]; DER s = { tmp, 0, sizeof(tmp) };
    dint(&s, v);
    dput(d, (BYTE)(0xA0 | tag)); dlen(d, s.n); dbytes(d, tmp, s.n);
}
static void dexp_oct(DER *d, int tag, const BYTE *b, DWORD n)
{
    DWORD inner = 1 + (n < 0x80 ? 1 : n < 0x100 ? 2 : 3) + n;   /* OCTET header + body */
    dput(d, (BYTE)(0xA0 | tag)); dlen(d, inner);
    dput(d, 0x04); dlen(d, n); dbytes(d, b, n);
}

/* Build KM_INDATA into out (returns DER length, or 0 on overflow).
 * Fields match the Android gatekeeper HAL: int0=uid, long0=challenge, bin0=current/provided password,
 * bin1=desired password, key=current/enrolled handle. The TA's swd_verify_input runs on enroll and requires bin0 to
 * be PRESENT (even if empty) and the current handle 'key' present too; a first-enroll (no existing credential) passes
 * them as zero-length octet strings, not as absent fields. */
static DWORD BuildIndata(BYTE *out, DWORD cap, ULONG cmd, ULONGLONG uid, int haveChal, ULONGLONG chal,
                         const BYTE *pwd, DWORD pwdLen, const BYTE *handle, DWORD handleLen)
{
    BYTE body[1024]; DER b = { body, 0, sizeof(body) };
    DER o;
    dint(&b, 3);            /* ver */
    dint(&b, 0x28);         /* km_ver */
    dint(&b, cmd);          /* cmd */
    dint(&b, 0);            /* pid */
    dexp_int(&b, 0, uid);   /* int0 = uid */
    if (haveChal) dexp_int(&b, 1, chal);                 /* long0 = challenge (verify) */
    if (cmd == 0x201) {                                  /* enroll: bin0 (current pwd) empty, bin1 = desired pwd, key empty */
        dexp_oct(&b, 3, NULL, 0);
        dexp_oct(&b, 4, pwd, pwdLen);
        dexp_oct(&b, 6, NULL, 0);
    } else {                                             /* verify: bin0 = provided pwd, key = enrolled handle */
        dexp_oct(&b, 3, pwd, pwdLen);
        dexp_oct(&b, 6, handle, handleLen);
    }
    if (b.n > b.cap) return 0;
    o.p = out; o.n = 0; o.cap = cap;
    dput(&o, 0x30); dlen(&o, b.n); dbytes(&o, body, b.n);
    return o.n > cap ? 0 : o.n;
}

/* ---- DER reader (find KM_OUTDATA and its fields) ---- */
static int rtag(const BYTE *p, DWORD n, DWORD *i, DWORD *len, DWORD *hdr)
{
    DWORD o = *i, L;
    if (o + 2 > n) return -1;
    BYTE t = p[o]; DWORD l = p[o + 1]; DWORD h = 2;
    if (l & 0x80) {
        DWORD k = l & 0x7f;
        if (k == 0 || k > 2 || o + 2 + k > n) return -1;
        l = 0; for (L = 0; L < k; L++) l = (l << 8) | p[o + 2 + L];
        h = 2 + k;
    }
    if (o + h + l > n) return -1;
    *i = o + h; *len = l; *hdr = h; (void)t;
    return p[o];
}
/* Parse KM_OUTDATA at [p,n): set *err (4th INTEGER) and copy the longest OCTET STRING under the optional
 * context tags into octOut. Returns 0 if a SEQUENCE was parsed. */
static int ParseOutdata(const BYTE *p, DWORD n, LONG *err, BYTE *octOut, DWORD *octLen, Q2QFP_GKLOG log)
{
    DWORD i = 0, len, hdr, end, intseen = 0, bestLen = 0;
    const BYTE *best = NULL;
    if (rtag(p, n, &i, &len, &hdr) != 0x30) return -1;
    end = i + len;
    *err = 0x7fffffff;
    while (i < end) {
        DWORD s = i, flen, fhdr;
        int tg = rtag(p, end, &i, &flen, &fhdr);
        if (tg < 0) break;
        if (tg == 0x02) {               /* INTEGER: ver, cmd, pid, err (4th) */
            if (++intseen == 4) {
                LONG v = 0; DWORD k;
                for (k = 0; k < flen && k < 4; k++) v = (v << 8) | p[i + k];
                if (flen && (p[i] & 0x80)) v -= (1L << (8 * flen)); /* sign-extend small negatives */
                *err = v;
            }
            i += flen;
        } else if ((tg & 0xE0) == 0xA0) {  /* EXPLICIT [k]: peek inner OCTET STRING */
            DWORD j = i, ilen, ihdr;
            int it = rtag(p, i + flen, &j, &ilen, &ihdr);
            if (log) log("gk: field ctx[%d] inner tag 0x%02x len %lu", tg & 0x1f, it < 0 ? 0 : it, it == 0x04 ? ilen : 0);
            /* handle (enroll) / HAT (verify) is bin0[2] or bin1[3]; ctx[5] is the TA log, ctx[4] par - never the payload */
            if (it == 0x04 && ((tg & 0x1f) == 2 || (tg & 0x1f) == 3) && ilen > bestLen) { best = p + j; bestLen = ilen; }
            i += flen;
        } else i += flen;
        (void)s;
    }
    if (best && bestLen <= *octLen) { memcpy(octOut, best, bestLen); *octLen = bestLen; }
    else *octLen = 0;
    if (log) {
        DWORD total = i < end ? end : i, o;
        log("gk: outdata err %ld oct %lu seqlen %lu", *err, *octLen, len);
        for (o = 0; o < len + hdr && o < 512; o += 32) {
            char s[140]; int k = 0; DWORD j;
            for (j = o; j < o + 32 && j < len + hdr; j++) k += _snprintf_s(s + k, sizeof(s) - k, _TRUNCATE, "%02x", p[j]);
            log("gk: raw +%03lx %s", o, s);
        }
        (void)total;
    }
    return 0;
}

/* Scan a buffer for a plausible KM_OUTDATA: a SEQUENCE (0x30) whose first child is a small INTEGER. Parses the
 * first match. Returns 0 on success. */
static int ScanOutdata(const BYTE *buf, DWORD n, LONG *err, BYTE *octOut, DWORD *octLen, DWORD cap, Q2QFP_GKLOG log)
{
    DWORD off;
    for (off = 0; off + 4 < n; off++) {
        if (buf[off] != 0x30) continue;
        /* a KM_OUTDATA body begins with INTEGER (0x02); require a byte-plausible length */
        DWORD i = off, len, hdr;
        if (rtag(buf, n, &i, &len, &hdr) != 0x30) continue;
        if (len < 6 || i + len > n || buf[i] != 0x02) continue;
        *octLen = cap;
        if (!ParseOutdata(buf + off, len + hdr, err, octOut, octLen, log)) {
            if (log) log("gk: KM_OUTDATA at +0x%lx len %lu", off, len);
            return 0;
        }
    }
    return -1;
}

/* Frame a DER KM_INDATA into req by mode and return the bytes sent. */
static DWORD FrameReq(BYTE *req, const BYTE *der, DWORD derLen, int mode)
{
    ZeroMemory(req, 0x2008);
    switch (mode) {
    case 0: *(ULONGLONG *)req = derLen; memcpy(req + 8, der, derLen); return 8 + derLen;      /* [u64 len][DER] */
    case 1: memcpy(req, der, derLen); return derLen;                                           /* DER alone */
    case 2: *(ULONG *)req = derLen; memcpy(req + 4, der, derLen); return 4 + derLen;           /* [u32 len][DER] */
    default: *(ULONG *)req = 0; *(ULONG *)(req + 4) = derLen; memcpy(req + 8, der, derLen); return 8 + derLen; /* [u32 cmd=0][u32 len][DER] */
    }
}

/* Send a KM_INDATA to skeymast, trying the framing modes in turn, and parse KM_OUTDATA from the reply (response
 * buffer, then the echoed request buffer). Logs every attempt so one phone run reveals the framing skeymast wants. */
static DWORD GkCall(const BYTE *der, DWORD derLen, LONG *err, BYTE *octOut, DWORD *octLen, Q2QFP_GKLOG log)
{
    Q2QFP_TA skm;
    BYTE *req = (BYTE *)VirtualAlloc(NULL, 0x2008, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    BYTE *rsp = (BYTE *)VirtualAlloc(NULL, 0x2008, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD e, ro = *octLen, sent;
    DWORD result = 4;
    int mode;
    if (!req || !rsp) { result = ERROR_OUTOFMEMORY; goto out; }
    e = TaOpenGuid(&skm, &(GUID){ 0x7e2b4c1d, 0x3a58, 0x4d9f, { 0xb6, 0xe2, 0x0f, 0x1a, 0x2c, 0x3b, 0x4d, 0x52 } });
    if (e) { if (log) log("gk: skeymast open err %lu", e); result = 2; goto out; }
    for (mode = 0; mode < 4; mode++) {
        sent = FrameReq(req, der, derLen, mode);
        ZeroMemory(rsp, 0x2008);
        e = TaSend(&skm, req, 0x2008, rsp, 0x2008);
        if (log) log("gk: mode %d send err %lu written %llu sent %lu rsp[0..7] %02x %02x %02x %02x %02x %02x %02x %02x",
                     mode, e, skm.LastWritten, sent, rsp[0], rsp[1], rsp[2], rsp[3], rsp[4], rsp[5], rsp[6], rsp[7]);
        if (e) continue;
        *octLen = ro;
        if (!ScanOutdata(rsp, 0x2008, err, octOut, octLen, ro, log)) { if (log) log("gk: mode %d OK from rsp", mode); result = 0; break; }
        *octLen = ro;
        if (!ScanOutdata(req, 0x2008, err, octOut, octLen, ro, log)) { if (log) log("gk: mode %d OK from req-echo", mode); result = 0; break; }
    }
    TaClose(&skm);
    if (result && log) log("gk: no KM_OUTDATA with any framing");
out:
    if (req) VirtualFree(req, 0, MEM_RELEASE);
    if (rsp) VirtualFree(rsp, 0, MEM_RELEASE);
    return result;
}

DWORD GkEnroll(const BYTE *pwd, DWORD pwdLen, BYTE *handleOut, DWORD *handleLen, Q2QFP_GKLOG log)
{
    BYTE der[1200];
    LONG err = 0;
    DWORD derLen, r;
    if (!pwd) { pwd = GK_PWD; pwdLen = sizeof(GK_PWD); }
    derLen = BuildIndata(der, sizeof(der), 0x201, GK_UID, 0, 0, pwd, pwdLen, NULL, 0);
    if (!derLen) return 10;
    r = GkCall(der, derLen, &err, handleOut, handleLen, log);
    if (log) log("gk: enroll result %lu err %ld handle %lu", r, err, *handleLen);
    if (r) return r;
    /* diagnostic: proceed with the handle even on a non-zero err, so one no-finger run reaches verify; the err is logged */
    if (err != 0 && err != 0x7fffffff && log) log("gk: enroll err %ld non-zero, trying verify with the %lu-byte blob anyway", err, *handleLen);
    return *handleLen ? 0 : 21;
}

DWORD GkVerify(ULONGLONG challenge, const BYTE *handle, DWORD handleLen, const BYTE *pwd, DWORD pwdLen,
               BYTE *hatOut, DWORD *hatLen, Q2QFP_GKLOG log)
{
    BYTE der[1200];
    LONG err = 0;
    DWORD derLen, r;
    if (!pwd) { pwd = GK_PWD; pwdLen = sizeof(GK_PWD); }
    derLen = BuildIndata(der, sizeof(der), 0x202, GK_UID, 1, challenge, pwd, pwdLen, handle, handleLen);
    if (!derLen) return 10;
    r = GkCall(der, derLen, &err, hatOut, hatLen, log);
    if (log) log("gk: verify result %lu err %ld hat %lu", r, err, *hatLen);
    if (r) return r;
    if (err != 0 && err != 0x7fffffff && log) log("gk: verify err %ld non-zero (hat %lu bytes)", err, *hatLen);
    return *hatLen ? 0 : 31;
}

DWORD FpGenerateChallenge(Q2QFP_TA *fp, ULONGLONG *challenge, Q2QFP_GKLOG log)
{
    /* securefp cmd 19 generate_challenge (2026-12-08, RE of the TA handler + Android check): the handler demands a request of
     * EXACTLY 0x40 bytes and a response of EXACTLY 0x80 bytes, otherwise it logs "invalid length" and answers 0x33 (the old
     * 0xa0c0/0xa0c0 call was the whole "PRNG failure"). Request {u32 19, u32 0, u32 param}; response: status u32 at +4,
     * echo of param at +0xc, challenge u64 at +0x10, uptime at +0x18, then a MAC. Verified on Android: status 0, a new
     * random challenge per call. */
    BYTE *req = (BYTE *)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    BYTE *rsp = (BYTE *)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD e, i;
    ULONG status;
    *challenge = 0;
    if (!req || !rsp) { if (req) VirtualFree(req, 0, MEM_RELEASE); if (rsp) VirtualFree(rsp, 0, MEM_RELEASE); return ERROR_OUTOFMEMORY; }
    ZeroMemory(req, 0x40);
    ZeroMemory(rsp, 0x80);
    *(ULONG *)req = TA_GENERATE_CHALLENGE;
    e = TaSend(fp, req, 0x40, rsp, 0x80);
    status = *(ULONG *)(rsp + 4);
    if (log) {
        char s[400]; int k = 0;
        for (i = 0; i + 4 <= 0x44 && k < (int)sizeof(s) - 12; i += 4) k += _snprintf_s(s + k, sizeof(s) - k, _TRUNCATE, " %08lx", *(ULONG *)(rsp + i));
        s[k] = 0;
        log("gk: challenge cmd19 (0x40/0x80) err %lu status 0x%lx rsp:%s", e, status, s);
    }
    if (!e && !status) *challenge = *(ULONGLONG *)(rsp + 0x10);
    if (log) log("gk: challenge = 0x%016llx", *challenge);
    VirtualFree(req, 0, MEM_RELEASE);
    VirtualFree(rsp, 0, MEM_RELEASE);
    return (e || status) ? (e ? e : 31) : 0;
}

DWORD FpPreEnroll(Q2QFP_TA *fp, ULONGLONG *challenge, Q2QFP_GKLOG log)
{
    /* The challenge hat_op checks (tl_hat_op_stub 0x9588: ctx->preEnrollChallenge at ctx+0x258241 == hat->challenge, else
     * 0x3d, fpr4) is NOT the one of cmd 19: it is set by the control command (cmd 12) with BAUTH opcode 0x2b (pre-enroll,
     * do_extra_control 0x9fcc/0xa6d0: 8 random bytes, also written to the output; 0x2c clears it). Control command layout
     * (handler 0x65c8): request EXACTLY 0xfa140 and response EXACTLY 0xfa040 bytes; req [0]=12, [8]=opcode, [0xc] a string
     * (copied when present), in_data at +0x10c with its length at +0xfa10c; the requested output length is read from the
     * RESPONSE buffer at +0xfa00c (>= 8 for pre-enroll); status at rsp+4, output at rsp+0xc, its length back at +0xfa00c. */
    BYTE *req = (BYTE *)VirtualAlloc(NULL, 0xfa140, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    BYTE *rsp = (BYTE *)VirtualAlloc(NULL, 0xfa040, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD e = ERROR_OUTOFMEMORY, i;
    ULONG status = 0, outLen = 0;
    *challenge = 0;
    if (!req || !rsp) goto out;
    *(ULONG *)req = 12;                   /* TA control */
    *(ULONG *)(req + 8) = 0x2b;           /* BAUTH pre-enroll */
    req[0xc] = '0';                       /* user id, as enroll_init */
    *(ULONG *)(req + 0xfa10c) = 0;        /* no in_data */
    *(ULONG *)(rsp + 0xfa00c) = 0x40;     /* output room (the TA wants >= 8) */
    e = TaSend(fp, req, 0xfa140, rsp, 0xfa040);
    status = *(ULONG *)(rsp + 4);
    outLen = *(ULONG *)(rsp + 0xfa00c);
    if (log) {
        char s[400]; int k = 0;
        for (i = 0; i + 4 <= 0x20 && k < (int)sizeof(s) - 12; i += 4) k += _snprintf_s(s + k, sizeof(s) - k, _TRUNCATE, " %08lx", *(ULONG *)(rsp + i));
        s[k] = 0;
        log("gk: pre-enroll (cmd 12 op 0x2b) err %lu written %llu status 0x%lx outlen %lu rsp:%s", e, fp->LastWritten, status, outLen, s);
    }
    /* fpr6: the TA keeps the challenge as the BIG-endian value of the 8 random bytes (0xc764 before the store at
     * ctx+0x258241) but outputs the raw bytes; the HAT must carry the big-endian value, else hat_op answers 0x3d. */
    if (!e && !status && outLen >= 8) *challenge = _byteswap_uint64(*(ULONGLONG *)(rsp + 0xc));
    if (log) log("gk: pre-enroll challenge = 0x%016llx", *challenge);
    if (!e && (status || outLen < 8)) e = 31;
out:
    if (req) VirtualFree(req, 0, MEM_RELEASE);
    if (rsp) VirtualFree(rsp, 0, MEM_RELEASE);
    return e;
}

DWORD FpHatOp(Q2QFP_TA *fp, const BYTE *hat, DWORD hatLen, Q2QFP_GKLOG log)
{
    /* securefp cmd 13 hat_op (2026-12-08, RE of the handler 0x7658 and tl_hat_op_stub 0x96b4): request EXACTLY 0x480 and
     * response EXACTLY 0x440 bytes (the HAL's 0x8c0 is one buffer = both), else 0x33. Layout: [0]=13, the hw_auth_token
     * (69 B, version byte 0) at +4, then an optional in_data at +0x4d with its u32 length at +0x44d (<= 0x400). With
     * in_data_len 0 (the "hidl" path) the TA checks hat->challenge == its last generate_challenge (cmd 19), then
     * IntegrityCheckAuthToken (HMAC-SHA256 of the first 0x25 bytes with the key from cmd 15 decap), then keeps the
     * secure user id. The old code put the HAT at +0x4d (in_data) and left +4 zero: 0x1c IntegrityCheckAuthToken. */
    BYTE *req = (BYTE *)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    BYTE *rsp = (BYTE *)VirtualAlloc(NULL, 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    DWORD e = ERROR_OUTOFMEMORY;
    if (!req || !rsp) goto out;
    ZeroMemory(req, 0x480);
    ZeroMemory(rsp, 0x440);
    *(ULONG *)req = TA_HAT_OP;            /* 13 */
    if (hatLen > 0x45) hatLen = 0x45;
    memcpy(req + 4, hat, hatLen);
    *(ULONG *)(req + 0x44d) = 0;          /* no in_data: the HAL's hidl path */
    e = TaSend(fp, req, 0x480, rsp, 0x440);
    if (log) log("gk: hat_op cmd13 (0x480/0x440, HAT at +4) err %lu ret 0x%lx status 0x%lx", e, *(ULONG *)rsp, *(ULONG *)(rsp + 4));
    if (!e && *(ULONG *)(rsp + 4)) e = 31;
out:
    if (req) VirtualFree(req, 0, MEM_RELEASE);
    if (rsp) VirtualFree(rsp, 0, MEM_RELEASE);
    return e;
}
