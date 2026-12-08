/* q2q_cpuplace (2026-12-08, front gb7): where Windows runs busy threads and how fast each core is.
 * usage: q2q_cpuplace.exe <seconds> <threads> [affinity hex|0] [priority: n|h]
 * Starts <threads> busy threads (no affinity unless given). Each runs a fixed integer kernel (dependent multiply-add chain +
 * xorshift, no memory traffic) in blocks of 2^16 iterations and samples GetCurrentProcessorNumber() after every block.
 * Prints one JSON line per thread: blocks per CPU, total blocks, blocks/s; and one line with the per-CPU totals.
 * Per-core speed = blocks per second while on that core (a block costs the same everywhere on the same core type).
 * Also prints the process/thread power-throttling (EcoQoS) state as Windows reports it.
 */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAXCPU 64
typedef struct {
    volatile LONG stop;
    unsigned long long blocks[MAXCPU];
    unsigned long long ticks[MAXCPU];   /* QPC ticks spent in blocks that ended on that cpu */
    unsigned long long total;
    unsigned long long sink;
} T;

static LARGE_INTEGER g_freq;

static DWORD WINAPI worker(LPVOID p)
{
    T *t = (T *)p;
    unsigned long long x = 0x9E3779B97F4A7C15ull ^ (unsigned long long)(ULONG_PTR)p, a = 1;
    LARGE_INTEGER t0, t1;
    QueryPerformanceCounter(&t0);
    while (!t->stop) {
        for (int i = 0; i < 65536; i++) {
            x ^= x << 13; x ^= x >> 7; x ^= x << 17;
            a = a * 6364136223846793005ull + x;
        }
        QueryPerformanceCounter(&t1);
        DWORD cpu = GetCurrentProcessorNumber();
        if (cpu < MAXCPU) { t->blocks[cpu]++; t->ticks[cpu] += (unsigned long long)(t1.QuadPart - t0.QuadPart); }
        t0 = t1;
        t->total++;
    }
    t->sink = a;
    return 0;
}

int main(int argc, char **argv)
{
    if (argc < 3) { fprintf(stderr, "usage: q2q_cpuplace <seconds> <threads> [affinity hex|0] [n|h]\n"); return 2; }
    int secs = atoi(argv[1]), n = atoi(argv[2]);
    unsigned long long aff = argc > 3 ? strtoull(argv[3], NULL, 16) : 0;
    int high = argc > 4 && argv[4][0] == 'h';
    if (n < 1 || n > 32 || secs < 1) return 2;
    QueryPerformanceFrequency(&g_freq);
    if (high) SetPriorityClass(GetCurrentProcess(), HIGH_PRIORITY_CLASS);
    PROCESS_POWER_THROTTLING_STATE pt = { PROCESS_POWER_THROTTLING_CURRENT_VERSION, 0, 0 };
    BOOL ptok = GetProcessInformation(GetCurrentProcess(), ProcessPowerThrottling, &pt, sizeof(pt));
    printf("{\"what\":\"start\",\"secs\":%d,\"threads\":%d,\"affinity\":\"%llx\",\"high\":%d,\"cpus\":%lu,"
           "\"power_throttling_query\":%d,\"control\":%lu,\"state\":%lu}\n",
           secs, n, aff, high, GetActiveProcessorCount(ALL_PROCESSOR_GROUPS), ptok, pt.ControlMask, pt.StateMask);
    fflush(stdout);
    T *ts = (T *)calloc((size_t)n, sizeof(T));
    HANDLE *hs = (HANDLE *)calloc((size_t)n, sizeof(HANDLE));
    if (!ts || !hs) return 3;
    for (int i = 0; i < n; i++) {
        hs[i] = CreateThread(NULL, 0, worker, &ts[i], CREATE_SUSPENDED, NULL);
        if (!hs[i]) return 4;
        if (aff) SetThreadAffinityMask(hs[i], (DWORD_PTR)aff);
        ResumeThread(hs[i]);
    }
    Sleep((DWORD)secs * 1000);
    for (int i = 0; i < n; i++) InterlockedExchange(&ts[i].stop, 1);
    WaitForMultipleObjects((DWORD)n, hs, TRUE, 10000);
    unsigned long long sumb[MAXCPU] = { 0 }, sumt[MAXCPU] = { 0 }, all = 0;
    for (int i = 0; i < n; i++) {
        printf("{\"what\":\"thread\",\"i\":%d,\"blocks\":%llu,\"per_s\":%.1f,\"on\":{", i, ts[i].total, (double)ts[i].total / secs);
        int first = 1;
        for (int c = 0; c < MAXCPU; c++) if (ts[i].blocks[c]) { printf("%s\"%d\":%llu", first ? "" : ",", c, ts[i].blocks[c]); first = 0; sumb[c] += ts[i].blocks[c]; sumt[c] += ts[i].ticks[c]; }
        printf("}}\n");
        all += ts[i].total;
    }
    printf("{\"what\":\"cpus\",\"total_blocks\":%llu,\"total_per_s\":%.1f,\"per_cpu\":{", all, (double)all / secs);
    int first = 1;
    for (int c = 0; c < MAXCPU; c++) if (sumb[c]) {
        double s = (double)sumt[c] / (double)g_freq.QuadPart;
        printf("%s\"%d\":{\"blocks\":%llu,\"busy_s\":%.2f,\"blocks_per_busy_s\":%.1f}", first ? "" : ",", c, sumb[c], s, s > 0 ? sumb[c] / s : 0.0);
        first = 0;
    }
    printf("}}\n");
    return 0;
}
