/*
 * q2qdiag: capture the modem's F3 (debug message) stream through the Qualcomm DiagRouter TCP transport (2026-11-25, WWAN option 2).
 *
 * DiagRouter (QCDIAGROUTER8350.sys, ACPI\QCOM1A13) with TransportType 0 is a WSK TCP *client* of ServerName:TCPPort
 * (127.0.0.1:2500 by INF default; WskSocket flags 2 = connection socket). This program takes the place of the DiagBridge
 * listener: it listens on 127.0.0.1:<port>, accepts the router, and speaks the standard HDLC diag protocol.
 *
 * Commands sent (read or log-enable ONLY; nothing that changes modem state):
 *   0x00 DIAG_VERNO_F, 0x7C DIAG_EXT_BUILD_ID_F, 0x7D/01 retrieve SSID ranges,
 *   0x7D/05 set all runtime message masks (MED..FATAL), 0x7D/04 per SSID range (LOW too for SSID 0 and 9).
 * No log mask (0x73), no event report (0x60), no NV/EFS/SPC/mode command is ever built by this program.
 *
 * Privacy: the raw stream stays in RAM and is never written. At the end the frames are decoded with the modem's own QShrink 4
 * database (text form of qdsp6m.qdb) and written filtered:
 *   - every message: time, ssid, level, file:line and the FORMAT string only (firmware constant, no arguments);
 *   - arguments substituted only when the file or text is in the EFS/key relevance list AND neither the file nor the text is in
 *     the identity/subscriber list; even then decimal runs >= 7 digits and hex runs >= 9 digits are masked.
 * Unknown frames: only command byte and length are counted.
 *
 * usage: q2qdiag.exe <outdir> <qsr4 db text> <capture seconds after masks> [port]
 * outdir receives state.txt (listening / connected / masks-set / done), run.txt (log), diag-f3.txt, diag-efs.txt, summary.txt.
 * A file <outdir>\stop.txt ends the capture early.
 */
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include <stdarg.h>
#include <ctype.h>

#pragma comment(lib, "ws2_32.lib")

#define ARENA_MAX (192u * 1024u * 1024u)
#define FRAME_MAX (64u * 1024u)

static char g_out[MAX_PATH];
static FILE *g_log;
static ULONGLONG g_t0;

static void logf_(const char *fmt, ...)
{
    va_list ap;
    ULONGLONG now = GetTickCount64();
    va_start(ap, fmt);
    if (g_log) {
        fprintf(g_log, "[up %.3f] ", now / 1000.0);
        vfprintf(g_log, fmt, ap);
        fputc('\n', g_log);
        fflush(g_log);
    }
    va_end(ap);
}

static void path_of(char *dst, size_t n, const char *name) { _snprintf_s(dst, n, _TRUNCATE, "%s\\%s", g_out, name); }

static void set_state(const char *s)
{
    char p[MAX_PATH];
    FILE *f;
    path_of(p, sizeof p, "state.txt");
    if (fopen_s(&f, p, "wb") == 0 && f) { fprintf(f, "%s up=%.3f\n", s, GetTickCount64() / 1000.0); fflush(f); fclose(f); }
    logf_("state %s", s);
}

/* ---- CRC-16/X-25 and HDLC ---- */
static uint16_t crc_tab[256];
static void crc_init(void)
{
    for (unsigned i = 0; i < 256; i++) {
        uint16_t c = (uint16_t)i;
        for (int k = 0; k < 8; k++) c = (c & 1) ? (uint16_t)((c >> 1) ^ 0x8408) : (uint16_t)(c >> 1);
        crc_tab[i] = c;
    }
}
static uint16_t crc16(const uint8_t *p, size_t n)
{
    uint16_t c = 0xFFFF;
    while (n--) c = (uint16_t)((c >> 8) ^ crc_tab[(c ^ *p++) & 0xFF]);
    return (uint16_t)(c ^ 0xFFFF);
}

static SOCKET g_sock = INVALID_SOCKET;
static volatile LONG g_nonhdlc;   /* 1 = router answered non-HDLC framing */

static int send_cmd(const uint8_t *body, size_t n)
{
    uint8_t buf[2048];
    size_t o = 0;
    if (n > 900) return -1;
    if (g_nonhdlc) {
        buf[o++] = 0x7E; buf[o++] = 0x01; buf[o++] = (uint8_t)(n & 0xFF); buf[o++] = (uint8_t)(n >> 8);
        memcpy(buf + o, body, n); o += n; buf[o++] = 0x7E;
    } else {
        uint8_t tmp[1024];
        uint16_t c = crc16(body, n);
        memcpy(tmp, body, n);
        tmp[n] = (uint8_t)(c & 0xFF); tmp[n + 1] = (uint8_t)(c >> 8);
        for (size_t i = 0; i < n + 2; i++) {
            if (tmp[i] == 0x7E || tmp[i] == 0x7D) { buf[o++] = 0x7D; buf[o++] = (uint8_t)(tmp[i] ^ 0x20); }
            else buf[o++] = tmp[i];
        }
        buf[o++] = 0x7E;
    }
    int r = send(g_sock, (const char *)buf, (int)o, 0);
    logf_("sent cmd 0x%02x%s len %u (%s) -> %d", body[0], n > 1 ? "" : "", (unsigned)n, g_nonhdlc ? "non-HDLC" : "HDLC", r);
    return r == (int)o ? 0 : -1;
}

/* ---- frame arena (RAM only) ---- */
typedef struct { uint32_t up_ms; uint32_t len; } fhdr;
static uint8_t *g_arena;
static size_t g_used;
static volatile LONG g_frames, g_crc_bad, g_overflow, g_drop_arena;
static volatile LONG64 g_bytes;
static SRWLOCK g_lock = SRWLOCK_INIT;
/* responses seen */
static volatile LONG g_seen_verno, g_seen_build, g_seen_ranges, g_seen_setall, g_seen_setrange;
static uint8_t g_ranges[512];
static volatile LONG g_ranges_len;

/* 2026-11-26 (ipa85): online EFS-outcome watch. The modem logs oem.c:165 "NV_PROD_CODE was read done." (QShrink 4 hash 2969)
   when it runs on a restored EFS with its provisioned items, and oem.c:174 "NV_PROD_CODE was read fail." (hash 2970) on an
   empty one (ipa79 good / ipa80, ipa84 bad). Each occurrence appends "<done|fail> up=<s>" to <outdir>\watch.txt, so the trial
   hook can decide right away. No arguments, no other content. */
static void watch_frame(const uint8_t *f, size_t n)
{
    if (f[0] == 0x98 && n > 8) { f += 8; n -= 8; }
    if (f[0] != 0x99 || n < 18) return;
    uint32_t h;
    memcpy(&h, f + 12, 4);
    if (h != 2969 && h != 2970) return;
    char p[MAX_PATH];
    FILE *w;
    path_of(p, sizeof p, "watch.txt");
    if (fopen_s(&w, p, "ab") == 0 && w) { fprintf(w, "%s up=%.3f\n", h == 2969 ? "done" : "fail", GetTickCount64() / 1000.0); fflush(w); fclose(w); }
    logf_("watch nvprod %s", h == 2969 ? "done" : "fail");
}

static void on_frame(const uint8_t *f, size_t n)
{
    InterlockedIncrement(&g_frames);
    if (!n) return;
    watch_frame(f, n);
    AcquireSRWLockExclusive(&g_lock);
    if (g_used + sizeof(fhdr) + n <= ARENA_MAX) {
        fhdr h;
        h.up_ms = (uint32_t)GetTickCount64();
        h.len = (uint32_t)n;
        memcpy(g_arena + g_used, &h, sizeof h);
        memcpy(g_arena + g_used + sizeof h, f, n);
        g_used += sizeof h + n;
    } else InterlockedIncrement(&g_drop_arena);
    ReleaseSRWLockExclusive(&g_lock);
    switch (f[0]) {
    case 0x00: InterlockedExchange(&g_seen_verno, 1); break;
    case 0x7C: InterlockedExchange(&g_seen_build, 1); break;
    case 0x7D:
        if (n >= 2 && f[1] == 0x01) {
            size_t m = n < sizeof g_ranges ? n : sizeof g_ranges;
            memcpy(g_ranges, f, m);
            InterlockedExchange(&g_ranges_len, (LONG)m);
            InterlockedExchange(&g_seen_ranges, 1);
        } else if (n >= 2 && f[1] == 0x05) InterlockedExchange(&g_seen_setall, 1);
        else if (n >= 2 && f[1] == 0x04) InterlockedIncrement(&g_seen_setrange);
        break;
    default: break;
    }
}

/* Stream decoder: HDLC (escape 7D, terminator 7E, CRC) or non-HDLC (7E 01 len16 payload 7E). */
static uint8_t g_fb[FRAME_MAX + 8];
static size_t g_fn;
static int g_esc;
static uint8_t g_nh[FRAME_MAX + 8];
static size_t g_nhn, g_nhneed;
static int g_nhmode;   /* 0 none, 1 collecting header, 2 collecting payload */

static void decode_bytes(const uint8_t *p, size_t n)
{
    for (size_t i = 0; i < n; i++) {
        uint8_t b = p[i];
        if (g_nhmode == 1) {
            g_nh[g_nhn++] = b;
            if (g_nhn == 4) {
                g_nhneed = (size_t)g_nh[2] | ((size_t)g_nh[3] << 8);
                if (g_nh[1] != 0x01 || g_nhneed == 0 || g_nhneed > FRAME_MAX) { g_nhmode = 0; g_fn = 0; g_esc = 0; }
                else g_nhmode = 2;
            }
            continue;
        }
        if (g_nhmode == 2) {
            g_nh[g_nhn++] = b;
            if (g_nhn == 4 + g_nhneed + 1) {
                if (b == 0x7E) { InterlockedExchange(&g_nonhdlc, 1); on_frame(g_nh + 4, g_nhneed); }
                else InterlockedIncrement(&g_crc_bad);
                g_nhmode = 0; g_fn = 0; g_esc = 0;
            }
            continue;
        }
        if (b == 0x7E) {
            if (g_fn >= 3) {
                uint16_t c = crc16(g_fb, g_fn - 2);
                if ((uint8_t)(c & 0xFF) == g_fb[g_fn - 2] && (uint8_t)(c >> 8) == g_fb[g_fn - 1]) on_frame(g_fb, g_fn - 2);
                else InterlockedIncrement(&g_crc_bad);
            } else if (g_fn == 0 && i + 1 < n && p[i + 1] == 0x01) {
                /* possible non-HDLC start: 7E 01 len len */
                g_nhmode = 1; g_nhn = 0; g_nh[g_nhn++] = 0x7E;
            }
            g_fn = 0; g_esc = 0;
            continue;
        }
        if (b == 0x7D) { g_esc = 1; continue; }
        if (g_esc) { b ^= 0x20; g_esc = 0; }
        if (g_fn < FRAME_MAX) g_fb[g_fn++] = b; else { InterlockedIncrement(&g_overflow); g_fn = 0; }
    }
}

static volatile LONG g_stop, g_reader_done;
static DWORD WINAPI reader(LPVOID unused)
{
    static uint8_t buf[256 * 1024];
    (void)unused;
    while (!g_stop) {
        int r = recv(g_sock, (char *)buf, (int)sizeof buf, 0);
        if (r <= 0) { logf_("recv end %d wsa %d", r, WSAGetLastError()); break; }
        InterlockedAdd64(&g_bytes, r);
        decode_bytes(buf, (size_t)r);
    }
    InterlockedExchange(&g_reader_done, 1);
    return 0;
}

static int wait_flag(volatile LONG *f, DWORD ms)
{
    ULONGLONG end = GetTickCount64() + ms;
    while (GetTickCount64() < end) { if (*f) return 1; if (g_reader_done) return 0; Sleep(20); }
    return *f ? 1 : 0;
}

static int stop_requested(void)
{
    char p[MAX_PATH];
    path_of(p, sizeof p, "stop.txt");
    return GetFileAttributesA(p) != INVALID_FILE_ATTRIBUTES;
}

/* ---- QShrink 4 database: "<hash>:<ss_mask>:<ssid>:<line>:<file>:<string>" ---- */
typedef struct { uint32_t hash; uint32_t ssmask; uint32_t ssid; uint32_t line; const char *file; const char *fmt; } qent;
static qent *g_q;
static size_t g_qn;
static int qcmp(const void *a, const void *b) { uint32_t x = ((const qent *)a)->hash, y = ((const qent *)b)->hash; return x < y ? -1 : x > y; }

static int load_qdb(const char *path)
{
    FILE *f;
    long sz;
    char *t;
    if (fopen_s(&f, path, "rb") || !f) return -1;
    fseek(f, 0, SEEK_END); sz = ftell(f); fseek(f, 0, SEEK_SET);
    t = (char *)malloc((size_t)sz + 1);
    if (!t || fread(t, 1, (size_t)sz, f) != (size_t)sz) { fclose(f); return -2; }
    fclose(f);
    t[sz] = 0;
    size_t cap = 400000;
    g_q = (qent *)malloc(cap * sizeof(qent));
    char *s = strstr(t, "<Content>");
    s = s ? strchr(s, '\n') : t;
    while (s && *s) {
        char *e = strchr(s, '\n');
        if (e) { *e = 0; if (e > s && e[-1] == '\r') e[-1] = 0; }
        char *fld[6];
        int k = 0;
        char *c = s;
        if (isdigit((unsigned char)*s)) {
            fld[k++] = c;
            while (k < 6 && (c = strchr(c, ':')) != NULL) { *c++ = 0; fld[k++] = c; }
            if (k == 6) {
                if (g_qn == cap) { cap *= 2; g_q = (qent *)realloc(g_q, cap * sizeof(qent)); }
                g_q[g_qn].hash = (uint32_t)strtoul(fld[0], NULL, 10);
                g_q[g_qn].ssmask = (uint32_t)strtoul(fld[1], NULL, 10);
                g_q[g_qn].ssid = (uint32_t)strtoul(fld[2], NULL, 10);
                g_q[g_qn].line = (uint32_t)strtoul(fld[3], NULL, 10);
                g_q[g_qn].file = fld[4];
                g_q[g_qn].fmt = fld[5];
                g_qn++;
            }
        }
        s = e ? e + 1 : NULL;
    }
    qsort(g_q, g_qn, sizeof(qent), qcmp);
    return 0;
}
static const qent *qfind(uint32_t h)
{
    size_t lo = 0, hi = g_qn;
    while (lo < hi) { size_t m = (lo + hi) / 2; if (g_q[m].hash < h) lo = m + 1; else if (g_q[m].hash > h) hi = m; else return &g_q[m]; }
    return NULL;
}

/* ---- filtering ---- */
static int ci_has(const char *s, const char *w)
{
    size_t n = strlen(w);
    for (; *s; s++) if (_strnicmp(s, w, n) == 0) return 1;
    return 0;
}
static const char *RELEVANT[] = { "fs_", "efs", "rmts", "rfs", "fsg", "golden", "hwkm", "ce_", "ceml", "secapi", "cass", "ss_sec",
    "ucenv", "crypto", "hmac", "cmac", "aes", "hw key", "hwkey", "key", "qsee", "tz", "mba", "pil", "auth", "sfs", "nv restor",
    "smem", "secboot", "sec_boot", "secure", "onechip", "fatal", "ds_rmnet", "rmnet", "ipa", "wda", "dpm", "ds_qmi", "dstask",
    "ps_", "sio", "a2_", "port", "ep ", "ep_", NULL };
static const char *IDENT[] = { "iin ", "imsi", "msin", "iccid", "imei", "meid", "esn", "eid", "msisdn", "mdn", "serial", "subscriber",
    "impi", "impu", "sip:", "tel:", "phone", "uim", "mmgsdi", "gstk", "pbm", "wms", "sms", "simlock", "gba", "iccid", "plmn_id",
    "mcc", "mnc", NULL };
static int in_list(const char *s, const char **l) { for (int i = 0; l[i]; i++) if (ci_has(s, l[i])) return 1; return 0; }
/* 2026-12-09 (after esimdg3): the UIM driver files print slot numbers, voltages, GPIO levels and timer values, not
   subscriber data; their arguments are formatted (then masked as every line: runs of >= 7 digits / >= 9 hex digits, and the kit
   masks runs of >= 3 again). Everything else with an IDENT word keeps the unformatted, identity-masked text. */
static const char *UIMDRV[] = { "uimdrv", "uim_rxtx", "uim_sigs", "uim_hotswap", "uimsub_manager", "uimgen", "uim_powerup_logging",
    "uimsam", "uim_supply_voltage", NULL };
static int starts_list(const char *s, const char **l) { for (int i = 0; l[i]; i++) if (_strnicmp(s, l[i], strlen(l[i])) == 0) return 1; return 0; }

/* mask decimal runs >= 7 and hex runs >= 9 in place */
static void mask_runs(char *s)
{
    size_t n = strlen(s);
    for (size_t i = 0; i < n;) {
        size_t j = i;
        while (j < n && isdigit((unsigned char)s[j])) j++;
        if (j - i >= 7) { for (size_t k = i; k < j; k++) s[k] = '#'; }
        size_t h = i;
        while (h < n && isxdigit((unsigned char)s[h])) h++;
        if (h - i >= 9) { for (size_t k = i; k < h; k++) s[k] = '#'; }
        size_t m = j > h ? j : h;
        i = m > i ? m : i + 1;
    }
}

/* identity/subscriber lines (any source, also pre-formatted text): mask every digit run >= 3 and every hex run >= 4 that has a digit */
static void mask_ident(char *s)
{
    size_t n = strlen(s);
    for (size_t i = 0; i < n;) {
        if (i > 0 && isalpha((unsigned char)s[i - 1]) && !isxdigit((unsigned char)s[i - 1])) { i++; continue; }
        size_t h = i; int dig = 0;
        while (h < n && isxdigit((unsigned char)s[h])) { if (isdigit((unsigned char)s[h])) dig = 1; h++; }
        size_t j = i;
        while (j < n && isdigit((unsigned char)s[j])) j++;
        if ((h - i >= 4 && dig) || j - i >= 3) { size_t e = (h - i >= 4 && dig) ? h : j; for (size_t k = i; k < e; k++) s[k] = '#'; i = e; continue; }
        i = h > i ? h : i + 1;
    }
}

/* minimal printf over 32-bit argument words */
static void fmt_args(char *out, size_t on, const char *fmt, const uint32_t *a, int na)
{
    size_t o = 0;
    int ai = 0;
    for (const char *p = fmt; *p && o + 32 < on; p++) {
        if (*p != '%') { out[o++] = *p; continue; }
        const char *q = p + 1;
        char spec[24];
        size_t sn = 0;
        spec[sn++] = '%';
        while (*q && strchr("-+ #0", *q) && sn < 8) spec[sn++] = *q++;
        while (*q && isdigit((unsigned char)*q) && sn < 14) spec[sn++] = *q++;
        if (*q == '.') { spec[sn++] = *q++; while (*q && isdigit((unsigned char)*q) && sn < 18) spec[sn++] = *q++; }
        int ll = 0;
        while (*q == 'l' || *q == 'h' || *q == 'z' || *q == 'j' || *q == 't') { if (*q == 'l' && q[1] == 'l') { ll = 1; q++; } q++; }
        char c = *q;
        if (!c) break;
        if (c == '%') { out[o++] = '%'; p = q; continue; }
        uint64_t v = 0;
        if (ai < na) v = a[ai++];
        if (ll && ai < na) v |= (uint64_t)a[ai++] << 32;
        char tmp[64];
        if (c == 'd' || c == 'i') { spec[sn++] = 'l'; spec[sn++] = 'l'; spec[sn++] = 'd'; spec[sn] = 0; _snprintf_s(tmp, sizeof tmp, _TRUNCATE, spec, ll ? (long long)v : (long long)(int32_t)v); }
        else if (c == 'u' || c == 'x' || c == 'X' || c == 'o') { spec[sn++] = 'l'; spec[sn++] = 'l'; spec[sn++] = c; spec[sn] = 0; _snprintf_s(tmp, sizeof tmp, _TRUNCATE, spec, (unsigned long long)v); }
        else if (c == 'c') { tmp[0] = (v >= 32 && v < 127) ? (char)v : '?'; tmp[1] = 0; }
        else if (c == 'p') _snprintf_s(tmp, sizeof tmp, _TRUNCATE, "0x%llx", (unsigned long long)v);
        else if (c == 's') strcpy_s(tmp, sizeof tmp, "<s>");
        else { _snprintf_s(tmp, sizeof tmp, _TRUNCATE, "<%c>", c); }
        size_t tl = strlen(tmp);
        if (o + tl >= on) break;
        memcpy(out + o, tmp, tl); o += tl;
        p = q;
    }
    out[o] = 0;
}

static void sanitize_ascii(char *s) { for (; *s; s++) if ((unsigned char)*s < 32 || (unsigned char)*s > 126) *s = '.'; }

typedef struct { char name[48]; uint32_t count; } fcount;
static fcount g_fc[4096];
static int g_fcn;
static void count_file(const char *f)
{
    for (int i = 0; i < g_fcn; i++) if (strcmp(g_fc[i].name, f) == 0) { g_fc[i].count++; return; }
    if (g_fcn < 4096) { strncpy_s(g_fc[g_fcn].name, sizeof g_fc[0].name, f, _TRUNCATE); g_fc[g_fcn].count = 1; g_fcn++; }
}

static uint32_t g_cmdcount[256];
static uint64_t g_ts0;
static uint32_t g_msgs, g_msg_args, g_msg_unknown;

static void emit_msg(FILE *all, FILE *efs, uint32_t up_ms, uint64_t ts, uint32_t ssid, uint32_t ssmask, const char *file, uint32_t line,
                     const char *fmt, const uint32_t *args, int na)
{
    char sfile[64], sfmt[600], text[1200];
    strncpy_s(sfile, sizeof sfile, file ? file : "?", _TRUNCATE);
    strncpy_s(sfmt, sizeof sfmt, fmt ? fmt : "?", _TRUNCATE);
    sanitize_ascii(sfile); sanitize_ascii(sfmt);
    if (!g_ts0 && ts) g_ts0 = ts;
    double mt = ts && g_ts0 ? (double)((int64_t)((ts >> 16) - (g_ts0 >> 16))) * 1.25 / 1000.0 : 0.0;
    int relevant = in_list(sfile, RELEVANT) || in_list(sfmt, RELEVANT);
    int ident = in_list(sfile, IDENT) || in_list(sfmt, IDENT);
    if (starts_list(sfile, UIMDRV) && !ci_has(sfmt, "iccid") && !ci_has(sfmt, "imsi") && !ci_has(sfmt, "eid")) { ident = 0; relevant = 1; }
    g_msgs++;
    count_file(sfile);
    if (relevant && !ident) {
        fmt_args(text, sizeof text, sfmt, args, na);
        sanitize_ascii(text);
        mask_runs(text);
        g_msg_args++;
    } else {
        strcpy_s(text, sizeof text, sfmt);
        mask_runs(text);
    }
    if (ident || in_list(text, IDENT)) mask_ident(text);
    if (all) fprintf(all, "up=%.3f mt=%.4f ss=%u lv=%x %s:%u %s%s\n", up_ms / 1000.0, mt, ssid, ssmask, sfile, line, (relevant && !ident) ? "" : "[fmt] ", text);
    if (efs && relevant && !ident) fprintf(efs, "up=%.3f mt=%.4f ss=%u lv=%x %s:%u %s\n", up_ms / 1000.0, mt, ssid, ssmask, sfile, line, text);
}

static void decode_frame(FILE *all, FILE *efs, FILE *sum, uint32_t up, const uint8_t *f, size_t n, int depth)
{
    uint32_t args[32];
    if (!n) return;
    g_cmdcount[f[0]]++;
    if (f[0] == 0x98 && n > 8 && depth == 0) { decode_frame(all, efs, sum, up, f + 8, n - 8, 1); return; }
    if (f[0] == 0x79 && n >= 20) {           /* DIAG_EXT_MSG_F: <BBBBQHHL> args fmt\0 file\0 */
        int na = f[2];
        uint64_t ts; uint16_t line, ssid; uint32_t mask;
        memcpy(&ts, f + 4, 8); memcpy(&line, f + 12, 2); memcpy(&ssid, f + 14, 2); memcpy(&mask, f + 16, 4);
        size_t o = 20 + (size_t)na * 4;
        if (o > n || na > 32) { g_msg_unknown++; return; }
        memcpy(args, f + 20, (size_t)na * 4);
        char fmtb[600] = { 0 }, fileb[96] = { 0 };
        size_t k = 0;
        while (o < n && f[o] && k < sizeof fmtb - 1) fmtb[k++] = (char)f[o++];
        while (o < n && f[o]) o++;
        o++;
        k = 0;
        while (o < n && f[o] && k < sizeof fileb - 1) fileb[k++] = (char)f[o++];
        emit_msg(all, efs, up, ts, ssid, mask, fileb, line, fmtb, args, na);
        return;
    }
    if (f[0] == 0x92 && n >= 24) {           /* QSR: <BBBBQHHL> hash args */
        int na = f[2];
        uint64_t ts; uint16_t line, ssid; uint32_t mask, h;
        memcpy(&ts, f + 4, 8); memcpy(&line, f + 12, 2); memcpy(&ssid, f + 14, 2); memcpy(&mask, f + 16, 4); memcpy(&h, f + 20, 4);
        if (na > 32 || 24 + (size_t)na * 4 > n) { g_msg_unknown++; return; }
        memcpy(args, f + 24, (size_t)na * 4);
        const qent *q = qfind(h);
        char unk[48];
        _snprintf_s(unk, sizeof unk, _TRUNCATE, "<qsr hash %u>", h);
        if (!q) g_msg_unknown++;
        emit_msg(all, efs, up, ts, ssid, mask, q ? q->file : "?", line, q ? q->fmt : unk, args, q ? na : 0);
        return;
    }
    if (f[0] == 0x99 && n >= 18) {           /* QSR4: <BBBBQLH> args (count = high nibble, size = low nibble) */
        int na = f[2] >> 4, as = f[2] & 0x0F;
        uint64_t ts; uint32_t h;
        memcpy(&ts, f + 4, 8); memcpy(&h, f + 12, 4);
        if ((size_t)18 + (size_t)na * as != n || as > 4) { g_msg_unknown++; return; }
        for (int i = 0; i < na; i++) {
            uint32_t v = 0;
            for (int b = 0; b < as; b++) v |= (uint32_t)f[18 + i * as + b] << (8 * b);
            args[i] = v;
        }
        const qent *q = qfind(h);
        char unk[48];
        _snprintf_s(unk, sizeof unk, _TRUNCATE, "<qsr4 hash %u>", h);
        if (!q) g_msg_unknown++;
        emit_msg(all, efs, up, ts, q ? q->ssid : 0, q ? q->ssmask : 0, q ? q->file : "?", q ? q->line : 0, q ? q->fmt : unk, args, q ? na : 0);
        return;
    }
    if (f[0] == 0x00 && n >= 47 && sum) {    /* VERNO: compile date/time, release date/time, chipset (no identity) */
        char t[64] = { 0 };
        memcpy(t, f + 1, 46);
        for (int i = 0; i < 46; i++) if ((unsigned char)t[i] < 32 || (unsigned char)t[i] > 126) t[i] = ' ';
        fprintf(sum, "VERNO response: %s\n", t);
        return;
    }
    if (f[0] == 0x7C && n > 12 && sum) {     /* EXT_BUILD_ID: strings after 12 bytes */
        char t[200] = { 0 };
        size_t m = n - 12 < sizeof t - 1 ? n - 12 : sizeof t - 1;
        memcpy(t, f + 12, m);
        for (size_t i = 0; i < m; i++) if ((unsigned char)t[i] < 32 || (unsigned char)t[i] > 126) t[i] = ' ';
        fprintf(sum, "EXT_BUILD_ID response: %s\n", t);
        return;
    }
    if (f[0] == 0x7D && sum && depth == 0) {
        fprintf(sum, "0x7D response sub %u len %u:", n > 1 ? f[1] : 0, (unsigned)n);
        for (size_t i = 0; i < n && i < 24; i++) fprintf(sum, " %02x", f[i]);
        fprintf(sum, "\n");
        return;
    }
}

/* 2026-11-26 (after ipa86/ipa87): optional 5th argument "focus". The full masks bury the data-service SSIDs: no message of any
   SSID above 94 reached a capture (RF 14 and MCPM 93 dominate and the modem reports log/msg allocation failures). In focus mode
   the set-all mask is 0 (off) and only SSID 0 (legacy, includes oem.c NV_PROD_CODE for the watch), 9 (EFS) and the range that
   holds 5000-5030 (DS rmnet/QMI and the modem IPA driver, ipa_*.c = SSID 5030) are enabled. Masks only; same commands. */
static int g_focus;
static void send_masks(void)
{
    /* set all runtime masks: 7D 05 00 00 <mask u32>; MED..FATAL (0x1E) everywhere, LOW too (0x1F) only for SSID 0 (legacy) and
       9 (file system / EFS), set per range below */
    uint8_t all[8] = { 0x7D, 0x05, 0x00, 0x00, 0x1E, 0x00, 0x00, 0x00 };
    if (g_focus) all[4] = 0x00;
    send_cmd(all, sizeof all);
    wait_flag(&g_seen_setall, 3000);
    logf_("set-all response seen=%ld", g_seen_setall);
    /* per range, from the 0x7D/01 response: <BBHHH> then num_ranges x (first u16, last u16) */
    if (g_seen_ranges && g_ranges_len >= 8) {
        uint16_t nr;
        memcpy(&nr, g_ranges + 4, 2);
        logf_("ssid ranges %u", nr);
        for (unsigned r = 0; r < nr && 8 + r * 4 + 4 <= (unsigned)g_ranges_len; r++) {
            uint16_t a, b;
            memcpy(&a, g_ranges + 8 + r * 4, 2); memcpy(&b, g_ranges + 10 + r * 4, 2);
            if (b < a || b - a > 200) { logf_("range %u-%u skipped", a, b); continue; }
            uint8_t pk[8 + 4 * 201];
            size_t o = 0;
            pk[o++] = 0x7D; pk[o++] = 0x04;
            memcpy(pk + o, &a, 2); o += 2; memcpy(pk + o, &b, 2); o += 2; pk[o++] = 0; pk[o++] = 0;
            int dsrange = (a <= 5030 && b >= 5000);
            if (g_focus && !(a == 0 || dsrange)) { Sleep(10); continue; }
            for (unsigned s = a; s <= b; s++) {
                uint32_t m = (s == 0 || s == 9) ? 0x1F : 0x1E;
                if (g_focus && !dsrange && s != 0 && s != 9) m = 0;
                memcpy(pk + o, &m, 4); o += 4;
            }
            if (o <= 900) send_cmd(pk, o);
            else logf_("range %u-%u too long, set-all only", a, b);
            Sleep(30);
        }
    }
}

int main(int argc, char **argv)
{
    char p[MAX_PATH];
    if (argc < 4) { fprintf(stderr, "usage: q2qdiag <outdir> <qsr4 text> <seconds> [port]\n"); return 2; }
    strncpy_s(g_out, sizeof g_out, argv[1], _TRUNCATE);
    CreateDirectoryA(g_out, NULL);
    path_of(p, sizeof p, "run.txt");
    if (fopen_s(&g_log, p, "ab") || !g_log) return 3;
    g_t0 = GetTickCount64();
    int secs = atoi(argv[3]);
    int port = argc > 4 ? atoi(argv[4]) : 2500;
    g_focus = argc > 5 && _stricmp(argv[5], "focus") == 0;
    logf_("q2qdiag start out=%s secs=%d port=%d focus=%d", g_out, secs, port, g_focus);
    crc_init();
    g_arena = (uint8_t *)VirtualAlloc(NULL, ARENA_MAX, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!g_arena) { logf_("arena alloc failed"); set_state("failed-alloc"); return 4; }
    WSADATA w;
    if (WSAStartup(MAKEWORD(2, 2), &w)) { set_state("failed-wsa"); return 5; }
    SOCKET ls = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
    BOOL ex = TRUE;
    setsockopt(ls, SOL_SOCKET, SO_EXCLUSIVEADDRUSE, (const char *)&ex, sizeof ex);
    struct sockaddr_in a;
    memset(&a, 0, sizeof a);
    a.sin_family = AF_INET; a.sin_port = htons((u_short)port); a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
    int mode_connect = 0;
    if (bind(ls, (struct sockaddr *)&a, sizeof a) || listen(ls, 1)) {
        logf_("bind/listen failed wsa %d: trying the router as a server", WSAGetLastError());
        closesocket(ls); ls = INVALID_SOCKET; mode_connect = 1;
    }
    if (!mode_connect) {
        set_state("listening");
        fd_set fs;
        struct timeval tv;
        ULONGLONG end = GetTickCount64() + 90000;
        while (GetTickCount64() < end && g_sock == INVALID_SOCKET) {
            FD_ZERO(&fs); FD_SET(ls, &fs); tv.tv_sec = 1; tv.tv_usec = 0;
            if (select(0, &fs, NULL, NULL, &tv) == 1) {
                struct sockaddr_in peer; int pl = sizeof peer;
                g_sock = accept(ls, (struct sockaddr *)&peer, &pl);
                if (g_sock != INVALID_SOCKET) logf_("accepted from 127.0.0.1:%u", ntohs(peer.sin_port));
            }
            if (stop_requested()) break;
        }
        closesocket(ls);
    } else {
        for (int i = 0; i < 30 && g_sock == INVALID_SOCKET; i++) {
            SOCKET s = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
            if (connect(s, (struct sockaddr *)&a, sizeof a) == 0) { g_sock = s; logf_("connected to the router"); break; }
            closesocket(s); Sleep(1000);
        }
    }
    if (g_sock == INVALID_SOCKET) { set_state("no-router-connection"); return 6; }
    set_state("connected");
    HANDLE th = CreateThread(NULL, 0, reader, NULL, 0, NULL);
    uint8_t verno[1] = { 0x00 };
    send_cmd(verno, 1);
    if (!wait_flag(&g_seen_verno, 3000) && !g_nonhdlc) {
        logf_("no HDLC VERNO answer in 3 s (bytes %lld frames %ld crcbad %ld); trying non-HDLC", g_bytes, g_frames, g_crc_bad);
        InterlockedExchange(&g_nonhdlc, 1);
        send_cmd(verno, 1);
        if (!wait_flag(&g_seen_verno, 3000)) { InterlockedExchange(&g_nonhdlc, 0); logf_("no VERNO answer either way"); }
    }
    logf_("verno seen=%ld framing=%s", g_seen_verno, g_nonhdlc ? "non-HDLC" : "HDLC");
    uint8_t build[1] = { 0x7C };
    send_cmd(build, 1);
    wait_flag(&g_seen_build, 2000);
    uint8_t rng[8] = { 0x7D, 0x01, 0, 0, 0, 0, 0, 0 };
    send_cmd(rng, 2);
    wait_flag(&g_seen_ranges, 2000);
    logf_("build seen=%ld ranges seen=%ld", g_seen_build, g_seen_ranges);
    send_masks();
    set_state("masks-set");
    ULONGLONG end = GetTickCount64() + (ULONGLONG)secs * 1000;
    LONG64 lastb = -1;
    /* 2026-12-09 (after esimdg1): re-arm. The router answers 0x7D/01 with the SSID ranges of the peripherals connected at that
       moment, and a peripheral that connects later (the modem, started by DataUp ~8 s after the masks) got no message in esimdg1
       (only the SLPI's). Ask for the ranges again and re-send the same masks at +10/20/30/45/60/90/120 s, then every 60 s. */
    static const int REARM[] = { 10, 20, 30, 45, 60, 90, 120 };
    ULONGLONG tm = GetTickCount64();
    int ri = 0;
    uint8_t prev[512];
    LONG prevlen = g_ranges_len;
    memcpy(prev, g_ranges, sizeof prev);
    while (GetTickCount64() < end && !g_reader_done && !stop_requested()) {
        Sleep(1000);
        if ((GetTickCount64() - g_t0) / 1000 % 10 == 0 && g_bytes != lastb) { lastb = g_bytes; logf_("bytes %lld frames %ld crcbad %ld", g_bytes, g_frames, g_crc_bad); }
        int due = ri < (int)(sizeof REARM / sizeof REARM[0]) ? REARM[ri] : 120 + 60 * (ri - (int)(sizeof REARM / sizeof REARM[0]) + 1);
        if ((GetTickCount64() - tm) / 1000 >= (ULONGLONG)due) {
            ri++;
            InterlockedExchange(&g_seen_ranges, 0);
            send_cmd(rng, 2);
            wait_flag(&g_seen_ranges, 2000);
            LONG len = g_ranges_len;
            int changed = len != prevlen || memcmp(prev, g_ranges, (size_t)len) != 0;
            uint16_t nr = 0;
            if (len >= 8) memcpy(&nr, g_ranges + 4, 2);
            logf_("rearm %d at +%d s: ranges seen=%ld count %u changed=%d", ri, due, g_seen_ranges, nr, changed);
            prevlen = len; memcpy(prev, g_ranges, sizeof prev);
            send_masks();
        }
    }
    InterlockedExchange(&g_stop, 1);
    shutdown(g_sock, SD_BOTH);
    closesocket(g_sock);
    WaitForSingleObject(th, 5000);
    logf_("capture end: bytes %lld frames %ld crcbad %ld overflow %ld arena-drop %ld arena %zu", g_bytes, g_frames, g_crc_bad, g_overflow, g_drop_arena, g_used);
    set_state("decoding");
    int qr = load_qdb(argv[2]);
    logf_("qdb load %d entries %zu", qr, g_qn);
    FILE *all = NULL, *efs = NULL, *sum = NULL;
    path_of(p, sizeof p, "diag-f3.txt"); fopen_s(&all, p, "wb");
    path_of(p, sizeof p, "diag-efs.txt"); fopen_s(&efs, p, "wb");
    path_of(p, sizeof p, "summary.txt"); fopen_s(&sum, p, "wb");
    for (size_t o = 0; o + sizeof(fhdr) <= g_used;) {
        fhdr h;
        memcpy(&h, g_arena + o, sizeof h);
        decode_frame(all, efs, sum, h.up_ms, g_arena + o + sizeof h, h.len, 0);
        o += sizeof h + h.len;
    }
    SecureZeroMemory(g_arena, g_used);
    if (sum) {
        fprintf(sum, "bytes %lld frames %ld crcbad %ld overflow %ld arena-drop %ld framing %s\n", g_bytes, g_frames, g_crc_bad, g_overflow, g_drop_arena, g_nonhdlc ? "non-HDLC" : "HDLC");
        fprintf(sum, "messages %u (with args %u, undecoded %u), qdb entries %zu\n", g_msgs, g_msg_args, g_msg_unknown, g_qn);
        fprintf(sum, "frames per command:");
        for (int i = 0; i < 256; i++) if (g_cmdcount[i]) fprintf(sum, " %02x:%u", i, g_cmdcount[i]);
        fprintf(sum, "\nmessages per file:\n");
        for (int i = 0; i < g_fcn; i++) fprintf(sum, "  %s %u\n", g_fc[i].name, g_fc[i].count);
        fclose(sum);
    }
    if (all) fclose(all);
    if (efs) fclose(efs);
    set_state("done");
    logf_("done");
    fclose(g_log);
    WSACleanup();
    return 0;
}
