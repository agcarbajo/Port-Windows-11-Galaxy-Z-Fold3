/*
 * q2qload (2026-11-26, mobile data, trial T1 / ipa86): a BOUNDED user-mode load generator for the Windows-booted phone.
 *
 * Purpose: reproduce the AP load that coincided with the only good EFS draw (ipa79: the user-shell start overlapped the
 * ~0.2 s in which the modem reads and opens its FSG). docs/wwan/GOOD_VS_BAD.md, hypothesis H1 (DDR / interconnect state
 * while the modem opens the FSG), trial T1; mode "cpu" is the T1b control (L1-resident, no DDR traffic).
 *
 *   q2qload.exe <log file> <copy|cpu> <threads 1..16> <MiB per buffer 1..256> <run ms 100..20000> [below]
 *
 *   copy: every thread owns two buffers of <MiB> MiB (source and destination), touches them once before the start, then
 *         copies source -> destination in 1 MiB memcpy chunks until the stop; no file I/O, no other system call.
 *   cpu : every thread owns one 16 KiB buffer (L1 resident) and runs an integer read-modify-write loop over it.
 *   below: worker threads at THREAD_PRIORITY_BELOW_NORMAL (default: normal priority, as the ipa79 shell work).
 *   tail=<ms> (2026-11-26, v2, after ipa90/ipa98): after <run ms> the workers stop one at a time, evenly spread over <ms>
 *         (100..20000; run + tail <= 20000), instead of all at once; without it the behaviour is exactly v1.
 *
 * Bounded: the run time is clamped to 20 s; the warm-up must finish in 20 s; the workers must stop within 5 s of the stop
 * flag, otherwise the process ends itself with ExitProcess. Nothing persists: no registry, no service, no file except the
 * log (opened, appended, flushed and closed per line, so the trace sees only a handful of writes outside the run window).
 * Log lines carry the uptime as GetTickCount64() / 1000, the same clock as the hook's [Environment]::TickCount.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_THREADS 16
#define CHUNK (1u << 20)
#define CPU_BYTES (16u * 1024u)

static const char *g_log;
static int g_mode_copy;
static size_t g_bytes;
static volatile LONG g_stop;
static volatile LONG g_ready;
static HANDLE g_start;

typedef struct {
    unsigned char *src, *dst;
    volatile LONG64 work;   /* bytes copied (copy) or bytes touched (cpu) */
    volatile LONG stop;     /* v2: per-thread stop for the tail */
    DWORD err;
} worker_t;

static worker_t g_w[MAX_THREADS];

static void logline(const char *fmt, ...)
{
    char line[512];
    ULONGLONG t = GetTickCount64();
    int n = _snprintf_s(line, sizeof line, _TRUNCATE, "up %llu.%03llu ", t / 1000, t % 1000);
    va_list ap;
    va_start(ap, fmt);
    if (n > 0) n += _vsnprintf_s(line + n, sizeof line - n, _TRUNCATE, fmt, ap);
    va_end(ap);
    if (n < 0) n = (int)strlen(line);
    if (n > (int)sizeof line - 3) n = (int)sizeof line - 3;
    line[n++] = '\r'; line[n++] = '\n'; line[n] = 0;
    fputs(line, stdout); fflush(stdout);
    HANDLE h = CreateFileA(g_log, FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, NULL);
    if (h != INVALID_HANDLE_VALUE) {
        DWORD w;
        WriteFile(h, line, (DWORD)n, &w, NULL);
        FlushFileBuffers(h);
        CloseHandle(h);
    }
}

static DWORD WINAPI worker(LPVOID arg)
{
    worker_t *w = (worker_t *)arg;
    if (g_mode_copy) {
        w->src = (unsigned char *)VirtualAlloc(NULL, g_bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        w->dst = (unsigned char *)VirtualAlloc(NULL, g_bytes, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!w->src || !w->dst) { w->err = GetLastError() ? GetLastError() : 1; InterlockedIncrement(&g_ready); return 1; }
        memset(w->src, 0x5A, g_bytes);   /* first touch: every page committed before the start */
        memset(w->dst, 0x00, g_bytes);
    } else {
        w->src = (unsigned char *)VirtualAlloc(NULL, CPU_BYTES, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
        if (!w->src) { w->err = GetLastError() ? GetLastError() : 1; InterlockedIncrement(&g_ready); return 1; }
        memset(w->src, 0x33, CPU_BYTES);
    }
    InterlockedIncrement(&g_ready);
    WaitForSingleObject(g_start, INFINITE);
    if (g_mode_copy) {
        size_t off = 0;
        while (!g_stop && !w->stop) {
            memcpy(w->dst + off, w->src + off, CHUNK);
            w->work += CHUNK;
            off += CHUNK;
            if (off + CHUNK > g_bytes) off = 0;
        }
    } else {
        volatile unsigned int *p = (volatile unsigned int *)w->src;
        unsigned int x = 0x9E3779B9u;
        while (!g_stop && !w->stop) {
            for (unsigned i = 0; i < CPU_BYTES / 4; i++) { x = x * 1664525u + 1013904223u; p[i] ^= x; }
            w->work += CPU_BYTES;
        }
    }
    return 0;
}

static long arg_num(const char *s, long lo, long hi)
{
    char *e = NULL;
    long v = strtol(s, &e, 10);
    if (!e || *e || v < lo || v > hi) return -1;
    return v;
}

int main(int argc, char **argv)
{
    if (argc < 6 || argc > 8) {
        fprintf(stderr, "usage: q2qload <log> <copy|cpu> <threads 1..16> <MiB 1..256> <run ms 100..20000> [below] [tail=<ms>]\n");
        return 64;
    }
    g_log = argv[1];
    if (!strcmp(argv[2], "copy")) g_mode_copy = 1;
    else if (strcmp(argv[2], "cpu")) { fprintf(stderr, "mode must be copy or cpu\n"); return 64; }
    long threads = arg_num(argv[3], 1, MAX_THREADS);
    long mib = arg_num(argv[4], 1, 256);
    long runms = arg_num(argv[5], 100, 20000);
    int below = 0; long tailms = 0; int bad = 0;
    for (int a = 6; a < argc; a++) {
        if (!strcmp(argv[a], "below") && !below) below = 1;
        else if (!strncmp(argv[a], "tail=", 5) && !tailms) { tailms = arg_num(argv[a] + 5, 100, 20000); if (tailms < 0) bad = 1; }
        else bad = 1;
    }
    if (threads < 0 || mib < 0 || runms < 0 || bad || runms + tailms > 20000) { fprintf(stderr, "argument out of range\n"); return 64; }
    g_bytes = (size_t)mib << 20;

    ULONGLONG t0 = GetTickCount64();
    logline("q2qload %s pid %lu mode=%s threads=%ld MiB/buffer=%ld run_ms=%ld tail_ms=%ld priority=%s cpus=%lu", tailms ? "v2" : "v1", GetCurrentProcessId(),
            argv[2], threads, mib, runms, tailms, below ? "below_normal" : "normal", GetActiveProcessorCount(ALL_PROCESSOR_GROUPS));
    g_start = CreateEventA(NULL, TRUE, FALSE, NULL);
    if (!g_start) { logline("q2qload error CreateEvent %lu", GetLastError()); return 2; }
    HANDLE th[MAX_THREADS];
    for (long i = 0; i < threads; i++) {
        th[i] = CreateThread(NULL, 0, worker, &g_w[i], 0, NULL);
        if (!th[i]) { logline("q2qload error CreateThread %lu", GetLastError()); g_stop = 1; SetEvent(g_start); ExitProcess(2); }
        if (below) SetThreadPriority(th[i], THREAD_PRIORITY_BELOW_NORMAL);
    }
    while (g_ready < threads) {
        if (GetTickCount64() - t0 > 20000) { logline("q2qload error warm-up not finished in 20 s (ready %ld of %ld): exit", g_ready, threads); ExitProcess(3); }
        Sleep(5);
    }
    for (long i = 0; i < threads; i++) {
        if (g_w[i].err) { logline("q2qload error thread %ld allocation failed (%lu): no load", i, g_w[i].err); g_stop = 1; SetEvent(g_start); ExitProcess(4); }
    }
    ULONGLONG ts = GetTickCount64();
    logline("q2qload ready warmup_ms=%llu", ts - t0);
    SetEvent(g_start);
    logline("q2qload start");
    Sleep((DWORD)runms);
    if (tailms) {
        ULONGLONG tt = GetTickCount64();
        logline("q2qload tail start threads=%ld tail_ms=%ld", threads, tailms);
        for (long k = 0; k < threads; k++) {
            ULONGLONG due = tt + (ULONGLONG)tailms * (ULONGLONG)(k + 1) / (ULONGLONG)threads;
            ULONGLONG now = GetTickCount64();
            if (due > now) Sleep((DWORD)(due - now));
            InterlockedExchange(&g_w[threads - 1 - k].stop, 1);
        }
        logline("q2qload tail end");
    }
    InterlockedExchange(&g_stop, 1);
    ULONGLONG te = GetTickCount64();
    DWORD wr = WaitForMultipleObjects((DWORD)threads, th, TRUE, 5000);
    LONG64 total = 0;
    for (long i = 0; i < threads; i++) total += g_w[i].work;
    double sec = (double)(te - ts) / 1000.0;
    double mbs = sec > 0 ? (double)total / 1048576.0 / sec : 0.0;
    logline("q2qload stop ran_ms=%llu workers_stopped=%s total_MiB=%lld MiB_per_s=%.0f (%s)", te - ts,
            wr == WAIT_TIMEOUT ? "NO" : "yes", total >> 20, mbs, g_mode_copy ? "copy: read+write counted once" : "cpu: L1 bytes touched");
    if (wr == WAIT_TIMEOUT) ExitProcess(5);
    for (long i = 0; i < threads; i++) {
        if (g_w[i].src) VirtualFree(g_w[i].src, 0, MEM_RELEASE);
        if (g_w[i].dst) VirtualFree(g_w[i].dst, 0, MEM_RELEASE);
        CloseHandle(th[i]);
    }
    logline("q2qload exit 0");
    return 0;
}
