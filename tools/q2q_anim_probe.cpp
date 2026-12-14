// q2q_anim_probe (2026-12-06, front "fluidity under load"): DWM frame timing sampled every 1 ms around timed window
// animations, and per-second system counters. Built by scripts/build_q2q_anim_probe.py (ARM64 for the phone, x64 to try it
// on a PC). Build (VS developer prompt, ARM64): cl /O2 /MT /EHsc q2q_anim_probe.cpp user32.lib gdi32.lib dwmapi.lib pdh.lib winmm.lib
//
// usage: q2q_anim_probe.exe ops <journal.jsonl> <label> <op> [<op> ...]     (interactive user session)
//        q2q_anim_probe.exe counters <journal.jsonl> <seconds> [interval ms] (any session; SYSTEM in the hook)
//        q2q_anim_probe.exe canary <journal.jsonl> <seconds> [interval ms]   (2026-12-13 stress: throttle canary; any session)
//        q2q_anim_probe.exe spin <journal.jsonl> <cpu mask hex> <seconds>     (2026-12-14: one busy thread pinned per mask bit)
// canary: every interval, on CPU 0 / 4 / 7 (one per cluster), a fixed dependent integer loop at TIME_CRITICAL priority:
//   cold = first run (the governor's clock for a short burst), warm = best of 3 after 50 ms of spinning (what the cluster can
//   deliver now; thermal / power limits). The loop length does not change; preemption only adds time.
// ops:
//   wait:<ms>          sample only
//   watch:<ms>         a 40x40 topmost "heartbeat" window repainted every frame, so DWM composes every vsync: any gap is
//                      DWM (or the GPU behind it) not producing a frame
//   own-min, own-max   minimize / maximize the probe's own window, then restore it (3 s each)
//   own-drag           move the own window every composition frame for 2 s (SetWindowPos + DwmFlush)
//   rot                primary display to the next orientation (ChangeDisplaySettingsEx, not persisted) and back, 4 s each
//   app-min:<exe>      the largest visible top-level window of that process: minimize, restore (ShowWindowAsync)
//   app-max:<exe>      maximize, restore
//   app-resp:<exe>     SendMessageTimeout(WM_NULL) round trip of that window
// Frame gaps: a gap counts only between two observed frames whose cFrame differs by exactly 1 (a starved sampler sees a
// jump of several frames and that interval is not a DWM gap). Each op row carries the absolute QPC of its start and the id
// of a marker thread created there (visible as a thread start in an ETW trace of the same boot).
// Nothing persistent is changed: the orientation change is dynamic (no CDS_UPDATEREGISTRY) and put back at once.
#define WIN32_LEAN_AND_MEAN
#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <pdh.h>
#include <pdhmsg.h>
#include <tlhelp32.h>
#include <timeapi.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <wchar.h>
#include <vector>
#include <string>
#include <algorithm>
#include <map>

static FILE *J;
static char Label[64] = "x";
static LARGE_INTEGER Freq;
static LONGLONG qpc(void) { LARGE_INTEGER t; QueryPerformanceCounter(&t); return t.QuadPart; }
static double qms(LONGLONG d) { return (double)d * 1000.0 / (double)Freq.QuadPart; }

static void jrow(const char *fmt, ...)
{
    if (!J) return;
    va_list ap;
    va_start(ap, fmt);
    vfprintf(J, fmt, ap);
    va_end(ap);
    fputc('\n', J);
    fflush(J);
}

/* ------------------------------------------------------------------ sampler ----------------------------------------- */
struct Frame { LONGLONG seen; LONGLONG compose; ULONGLONG cframe; };
static const size_t MaxFrames = 1u << 20;
static Frame *Frames;
static volatile LONG NFrames;
static volatile LONG SamplerRun = 1;
static volatile LONGLONG RefreshPeriod;
struct Loop { LONGLONG at; LONGLONG len; };
static Loop *Loops;          /* sampler iterations longer than 20 ms (the sampler itself starved) */
static volatile LONG NLoops;
static volatile LONGLONG CallMax;
static volatile LONG CallFails;

static DWORD WINAPI sampler(LPVOID)
{
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_TIME_CRITICAL);
    ULONGLONG last = 0;
    LONGLONG prev = qpc();
    const LONGLONG long20 = Freq.QuadPart / 50;
    while (SamplerRun) {
        DWM_TIMING_INFO t;
        ZeroMemory(&t, sizeof(t));
        t.cbSize = sizeof(t);
        LONGLONG a = qpc();
        HRESULT hr = DwmGetCompositionTimingInfo(nullptr, &t);
        LONGLONG b = qpc();
        if (b - a > CallMax) CallMax = b - a;
        if (FAILED(hr)) InterlockedIncrement(&CallFails);
        else {
            if (!RefreshPeriod && t.qpcRefreshPeriod) RefreshPeriod = (LONGLONG)t.qpcRefreshPeriod;
            if (t.cFrame != last) {
                LONG n = NFrames;
                if ((size_t)n < MaxFrames) {
                    Frames[n].seen = b;
                    Frames[n].compose = (LONGLONG)t.qpcCompose;
                    Frames[n].cframe = t.cFrame;
                    MemoryBarrier();
                    NFrames = n + 1;
                }
                last = t.cFrame;
            }
        }
        if (a - prev > long20) {
            LONG n = NLoops;
            if (n < 65536) { Loops[n].at = prev; Loops[n].len = a - prev; MemoryBarrier(); NLoops = n + 1; }
        }
        prev = a;
        Sleep(1);
    }
    return 0;
}

/* Summary of the frames seen in [t0, t1). */
struct Sum {
    double first_ms = -1, last_ms = -1, max_gap = 0, loop_max = 0;
    long long frames = 0;
    int slow = 0, multi = 0;
    std::string gaps;
};

static Sum summarize(LONGLONG t0, LONGLONG t1)
{
    Sum s;
    LONG n = NFrames;
    MemoryBarrier();
    double period = RefreshPeriod ? qms(RefreshPeriod) : 8.33;
    int ngaps = 0;
    const Frame *before = nullptr, *prevf = nullptr;
    for (LONG i = 0; i < n; ++i) {
        const Frame &f = Frames[i];
        if (f.seen < t0) { before = &f; continue; }
        if (f.seen >= t1) break;
        if (s.first_ms < 0) s.first_ms = qms(f.seen - t0);
        s.last_ms = qms(f.seen - t0);
        if (prevf) {
            ULONGLONG k = f.cframe - prevf->cframe;
            double g = qms(f.seen - prevf->seen);
            if (k == 1) {
                if (g > s.max_gap) s.max_gap = g;
                if (g > 1.5 * period) ++s.slow;
                if (g >= 50.0 && ngaps < 12) {
                    char b[48];
                    snprintf(b, sizeof(b), "%s%.0f+%.0f", ngaps ? " " : "", qms(prevf->seen - t0), g);
                    s.gaps += b;
                    ++ngaps;
                }
            } else ++s.multi;
        }
        prevf = &f;
    }
    if (prevf) s.frames = (long long)(prevf->cframe - (before ? before->cframe : Frames[0].cframe));
    LONG m = NLoops;
    MemoryBarrier();
    for (LONG i = 0; i < m; ++i)
        if (Loops[i].at + Loops[i].len >= t0 && Loops[i].at < t1 && qms(Loops[i].len) > s.loop_max) s.loop_max = qms(Loops[i].len);
    return s;
}

/* ------------------------------------------------------------------ marker threads (ETW alignment) --------------- */
static DWORD WINAPI marker_proc(LPVOID) { return 0; }
static DWORD marker(void)
{
    DWORD tid = 0;
    HANDLE h = CreateThread(nullptr, 0, marker_proc, nullptr, 0, &tid);
    if (h) { WaitForSingleObject(h, 1000); CloseHandle(h); }
    return tid;
}

/* ------------------------------------------------------------------ windows ---------------------------------------- */
static HWND Own;
static int OwnColor;
static LRESULT CALLBACK own_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT rc;
        GetClientRect(w, &rc);
        for (int y = 0; y < rc.bottom; y += 24) {
            int v = (y / 24 * 37 + OwnColor) & 255;
            HBRUSH b = CreateSolidBrush(RGB(v, 255 - v, (v * 3) & 255));
            RECT band = {0, y, rc.right, y + 24};
            FillRect(dc, &band, b);
            DeleteObject(b);
        }
        SetBkMode(dc, TRANSPARENT);
        TextOutA(dc, 24, 24, "q2q anim probe", 14);
        EndPaint(w, &ps);
        return 0;
    }
    if (m == WM_CLOSE) return 0;
    return DefWindowProcW(w, m, wp, lp);
}

static void pump(void)
{
    MSG msg;
    while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) { TranslateMessage(&msg); DispatchMessageW(&msg); }
}

/* cond: 0 none, 1 iconic, 2 not iconic, 3 zoomed, 4 not zoomed. Returns ms until cond held (-1 never). */
static double wait_pump(DWORD ms, HWND target = nullptr, int cond = 0, LONGLONG from = 0)
{
    LONGLONG end = qpc() + (LONGLONG)ms * Freq.QuadPart / 1000;
    double settle = -1;
    for (;;) {
        pump();
        if (cond && settle < 0 && target) {
            BOOL ic = IsIconic(target), zo = IsZoomed(target);
            if ((cond == 1 && ic) || (cond == 2 && !ic) || (cond == 3 && zo) || (cond == 4 && !zo && !ic)) settle = qms(qpc() - from);
        }
        LONGLONG now = qpc();
        if (now >= end) break;
        DWORD left = (DWORD)((end - now) * 1000 / Freq.QuadPart);
        MsgWaitForMultipleObjects(0, nullptr, FALSE, std::min<DWORD>(left, cond ? 5 : 20), QS_ALLINPUT);
    }
    return settle;
}

/* heartbeat: its own thread and window */
static volatile LONG BeatOn;
static HANDLE BeatEvent;
static volatile LONG BeatFrames;
static LRESULT CALLBACK beat_proc(HWND w, UINT m, WPARAM wp, LPARAM lp)
{
    if (m == WM_PAINT) {
        PAINTSTRUCT ps;
        HDC dc = BeginPaint(w, &ps);
        RECT rc;
        GetClientRect(w, &rc);
        int v = (BeatFrames * 7) & 255;
        HBRUSH b = CreateSolidBrush(RGB(v, 128, 255 - v));
        FillRect(dc, &rc, b);
        DeleteObject(b);
        EndPaint(w, &ps);
        return 0;
    }
    return DefWindowProcW(w, m, wp, lp);
}
static DWORD WINAPI beat_thread(LPVOID)
{
    WNDCLASSW c = {};
    c.lpfnWndProc = beat_proc;
    c.hInstance = GetModuleHandleW(nullptr);
    c.lpszClassName = L"Q2qAnimBeat";
    RegisterClassW(&c);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    HWND w = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, c.lpszClassName, L"q2q beat", WS_POPUP,
                             0, sh - 40, 40, 40, nullptr, nullptr, c.hInstance, nullptr);
    bool shown = false;
    for (;;) {
        if (!BeatOn) {
            if (shown) { ShowWindow(w, SW_HIDE); shown = false; }
            pump();
            MsgWaitForMultipleObjects(1, &BeatEvent, FALSE, 50, QS_ALLINPUT);
            if (BeatOn < 0) break;
            continue;
        }
        if (!shown) { ShowWindow(w, SW_SHOWNOACTIVATE); shown = true; }
        InterlockedIncrement(&BeatFrames);
        InvalidateRect(w, nullptr, FALSE);
        UpdateWindow(w);
        pump();
        DwmFlush();
    }
    DestroyWindow(w);
    return 0;
}

/* ------------------------------------------------------------------ app windows ------------------------------------ */
struct Find { DWORD pid_match[256]; int npid; HWND best; long long area; DWORD pid; };
static BOOL CALLBACK find_proc(HWND w, LPARAM lp)
{
    Find *f = (Find *)lp;
    if (!IsWindowVisible(w) || GetWindow(w, GW_OWNER)) return TRUE;
    LONG st = GetWindowLongW(w, GWL_STYLE), ex = GetWindowLongW(w, GWL_EXSTYLE);
    if (!(st & WS_CAPTION) && !(st & WS_THICKFRAME)) {
        if (!(st & WS_MINIMIZEBOX)) return TRUE;
    }
    if (ex & WS_EX_TOOLWINDOW) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(w, &pid);
    bool ok = false;
    for (int i = 0; i < f->npid; ++i) if (f->pid_match[i] == pid) ok = true;
    if (!ok) return TRUE;
    if (GetWindowTextLengthW(w) == 0) return TRUE;
    WINDOWPLACEMENT wp = {sizeof(wp)};
    GetWindowPlacement(w, &wp);
    RECT r = wp.rcNormalPosition;
    long long a = (long long)(r.right - r.left) * (r.bottom - r.top);
    if (IsZoomed(w)) a += 1000000000LL;
    if (a > f->area) { f->area = a; f->best = w; f->pid = pid; }
    return TRUE;
}
static HWND find_app(const char *exe, DWORD *pid)
{
    Find f = {};
    wchar_t wexe[MAX_PATH];
    MultiByteToWideChar(CP_UTF8, 0, exe, -1, wexe, MAX_PATH);
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    PROCESSENTRY32W pe = {sizeof(pe)};
    if (snap != INVALID_HANDLE_VALUE) {
        for (BOOL ok = Process32FirstW(snap, &pe); ok && f.npid < 256; ok = Process32NextW(snap, &pe))
            if (!_wcsicmp(pe.szExeFile, wexe)) f.pid_match[f.npid++] = pe.th32ProcessID;
        CloseHandle(snap);
    }
    if (!f.npid) return nullptr;
    EnumWindows(find_proc, (LPARAM)&f);
    if (pid) *pid = f.pid;
    return f.best;
}

/* ------------------------------------------------------------------ op rows ---------------------------------------- */
static void op_row(const char *op, const char *target, LONGLONG t0, double call_ms, double settle_ms, DWORD mtid,
                   DWORD window_ms, const char *extra)
{
    Sum s = summarize(t0, t0 + (LONGLONG)window_ms * Freq.QuadPart / 1000);
    jrow("{\"label\":\"%s\",\"op\":\"%s\",\"target\":\"%s\",\"qpc\":%lld,\"up_ms\":%llu,\"marker_tid\":%lu,\"call_ms\":%.1f,"
         "\"settle_ms\":%.1f,\"first_ms\":%.1f,\"last_ms\":%.1f,\"frames\":%lld,\"max_gap_ms\":%.1f,\"slow\":%d,\"multi\":%d,"
         "\"loop_max_ms\":%.1f,\"gaps\":\"%s\",\"window_ms\":%lu%s%s}",
         Label, op, target, t0, GetTickCount64(), mtid, call_ms, settle_ms, s.first_ms, s.last_ms, s.frames, s.max_gap, s.slow,
         s.multi, s.loop_max, s.gaps.c_str(), window_ms, extra && *extra ? "," : "", extra ? extra : "");
}

static double timed_show(HWND w, int cmd, bool async)
{
    LONGLONG a = qpc();
    if (async) ShowWindowAsync(w, cmd);
    else ShowWindow(w, cmd);
    return qms(qpc() - a);
}

static void op_own(int maxi)
{
    const char *n1 = maxi ? "own-max" : "own-min", *n2 = maxi ? "own-max-restore" : "own-min-restore";
    DWORD tid = marker();
    LONGLONG t0 = qpc();
    double c = timed_show(Own, maxi ? SW_MAXIMIZE : SW_MINIMIZE, false);
    double st = wait_pump(3000, Own, maxi ? 3 : 1, t0);
    op_row(n1, "own", t0, c, st, tid, 3000, nullptr);
    tid = marker();
    t0 = qpc();
    c = timed_show(Own, SW_RESTORE, false);
    st = wait_pump(3000, Own, 4, t0);
    op_row(n2, "own", t0, c, st, tid, 3000, nullptr);
}

static void op_drag(void)
{
    RECT r;
    GetWindowRect(Own, &r);
    int sw = GetSystemMetrics(SM_CXSCREEN), x = r.left, dx = 8, n = 0;
    std::vector<double> step;
    DWORD tid = marker();
    LONGLONG t0 = qpc(), last = t0;
    while (qms(qpc() - t0) < 2000.0) {
        x += dx;
        if (x > sw / 3 || x < 0) dx = -dx;
        SetWindowPos(Own, nullptr, x, r.top + (n % 40), 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        pump();
        DwmFlush();
        LONGLONG now = qpc();
        step.push_back(qms(now - last));
        last = now;
        ++n;
    }
    SetWindowPos(Own, nullptr, r.left, r.top, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
    std::sort(step.begin(), step.end());
    double period = RefreshPeriod ? qms(RefreshPeriod) : 8.33;
    int two = 0;
    for (double v : step) if (v > 1.5 * period) ++two;
    char extra[200];
    snprintf(extra, sizeof(extra), "\"steps\":%zu,\"step_p50\":%.2f,\"step_p95\":%.2f,\"step_max\":%.1f,\"step_2vsync\":%d",
             step.size(), step.empty() ? 0 : step[step.size() / 2], step.empty() ? 0 : step[step.size() * 95 / 100],
             step.empty() ? 0 : step.back(), two);
    op_row("own-drag", "own", t0, 0, -1, tid, 2000, extra);
    wait_pump(500);
}

static bool primary_device(wchar_t *name)
{
    DISPLAY_DEVICEW d = {sizeof(d)};
    for (DWORD i = 0; EnumDisplayDevicesW(nullptr, i, &d, 0); ++i) {
        if (d.StateFlags & DISPLAY_DEVICE_PRIMARY_DEVICE) { wcscpy_s(name, 32, d.DeviceName); return true; }
        d.cb = sizeof(d);
    }
    return false;
}

static void op_rot(void)
{
    wchar_t dev[32];
    if (!primary_device(dev)) { jrow("{\"label\":\"%s\",\"op\":\"rot\",\"error\":\"no primary device\"}", Label); return; }
    DEVMODEW cur = {};
    cur.dmSize = sizeof(cur);
    if (!EnumDisplaySettingsExW(dev, ENUM_CURRENT_SETTINGS, &cur, 0)) {
        jrow("{\"label\":\"%s\",\"op\":\"rot\",\"error\":\"EnumDisplaySettingsEx %lu\"}", Label, GetLastError());
        return;
    }
    DWORD o0 = cur.dmDisplayOrientation, w0 = cur.dmPelsWidth, h0 = cur.dmPelsHeight;
    for (int pass = 0; pass < 2; ++pass) {
        DEVMODEW dm = cur;
        DWORD o = pass ? o0 : (o0 + 1) % 4;
        bool swap = ((o0 ^ o) & 1) != 0;
        dm.dmDisplayOrientation = o;
        dm.dmPelsWidth = swap ? h0 : w0;
        dm.dmPelsHeight = swap ? w0 : h0;
        dm.dmFields = DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
        DWORD tid = marker();
        LONGLONG t0 = qpc();
        LONG rc = ChangeDisplaySettingsExW(dev, &dm, nullptr, 0, nullptr);
        double c = qms(qpc() - t0);
        wait_pump(pass ? 4000 : 4000);
        DEVMODEW now = {};
        now.dmSize = sizeof(now);
        EnumDisplaySettingsExW(dev, ENUM_CURRENT_SETTINGS, &now, 0);
        char extra[160];
        snprintf(extra, sizeof(extra), "\"cds_rc\":%ld,\"orient_from\":%lu,\"orient_to\":%lu,\"orient_now\":%lu,\"size_now\":\"%lux%lu\"",
                 rc, pass ? (o0 + 1) % 4 : o0, o, now.dmDisplayOrientation, now.dmPelsWidth, now.dmPelsHeight);
        op_row(pass ? "rot-back" : "rot", "primary", t0, c, -1, tid, 4000, extra);
        if (rc != DISP_CHANGE_SUCCESSFUL && !pass) break;
    }
    DEVMODEW fin = {};
    fin.dmSize = sizeof(fin);
    EnumDisplaySettingsExW(dev, ENUM_CURRENT_SETTINGS, &fin, 0);
    if (fin.dmDisplayOrientation != o0) {
        DEVMODEW dm = cur;
        dm.dmFields = DM_DISPLAYORIENTATION | DM_PELSWIDTH | DM_PELSHEIGHT;
        LONG rc = ChangeDisplaySettingsExW(dev, &dm, nullptr, 0, nullptr);
        jrow("{\"label\":\"%s\",\"op\":\"rot-fixup\",\"rc\":%ld,\"orient_was\":%lu}", Label, rc, fin.dmDisplayOrientation);
        wait_pump(3000);
    }
}

static double resp_ms(HWND w)
{
    DWORD_PTR r = 0;
    LONGLONG a = qpc();
    LRESULT ok = SendMessageTimeoutW(w, WM_NULL, 0, 0, SMTO_NORMAL, 5000, &r);
    double ms = qms(qpc() - a);
    return ok ? ms : -ms;
}

static void op_app(const char *kind, const char *exe)
{
    DWORD pid = 0;
    HWND w = find_app(exe, &pid);
    if (!w) { jrow("{\"label\":\"%s\",\"op\":\"%s\",\"target\":\"%s\",\"error\":\"no window\"}", Label, kind, exe); return; }
    char extra[128];
    double r0 = resp_ms(w);
    snprintf(extra, sizeof(extra), "\"pid\":%lu,\"resp_ms\":%.1f,\"zoomed\":%d,\"iconic\":%d", pid, r0, IsZoomed(w) ? 1 : 0, IsIconic(w) ? 1 : 0);
    if (!strcmp(kind, "app-resp")) { op_row(kind, exe, qpc(), r0, -1, 0, 1, extra); return; }
    bool maxi = !strcmp(kind, "app-max");
    if (IsIconic(w) || (maxi && IsZoomed(w))) { ShowWindowAsync(w, SW_RESTORE); wait_pump(2500); }
    DWORD tid = marker();
    LONGLONG t0 = qpc();
    double c = timed_show(w, maxi ? SW_MAXIMIZE : SW_MINIMIZE, true);
    double st = wait_pump(3500, w, maxi ? 3 : 1, t0);
    op_row(maxi ? "app-max" : "app-min", exe, t0, c, st, tid, 3500, extra);
    tid = marker();
    t0 = qpc();
    c = timed_show(w, SW_RESTORE, true);
    st = wait_pump(3500, w, 4, t0);
    snprintf(extra, sizeof(extra), "\"pid\":%lu,\"resp_after_ms\":%.1f", pid, resp_ms(w));
    op_row(maxi ? "app-max-restore" : "app-min-restore", exe, t0, c, st, tid, 3500, extra);
}

static void op_window(const char *kind, DWORD ms, bool beat)
{
    if (beat) { BeatOn = 1; SetEvent(BeatEvent); wait_pump(300); }
    LONG b0 = BeatFrames;
    DWORD tid = marker();
    LONGLONG t0 = qpc();
    wait_pump(ms);
    char extra[64];
    snprintf(extra, sizeof(extra), "\"beat_frames\":%ld", BeatFrames - b0);
    op_row(kind, beat ? "beat" : "-", t0, 0, -1, tid, ms, extra);
    if (beat) { BeatOn = 0; SetEvent(BeatEvent); wait_pump(100); }
}

static int run_ops(int argc, char **argv)
{
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    timeBeginPeriod(1);
    /* the display must stay on through the trial: a zero mouse move resets the idle timer (no pixel moves) */
    INPUT in = {};
    in.type = INPUT_MOUSE;
    in.mi.dwFlags = MOUSEEVENTF_MOVE;
    SendInput(1, &in, sizeof(in));
    SetThreadExecutionState(ES_DISPLAY_REQUIRED | ES_SYSTEM_REQUIRED);
    Frames = (Frame *)VirtualAlloc(nullptr, MaxFrames * sizeof(Frame), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    Loops = (Loop *)VirtualAlloc(nullptr, 65536 * sizeof(Loop), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (!Frames || !Loops) return 4;
    BOOL anim = FALSE, client = FALSE;
    ANIMATIONINFO ai = {sizeof(ai)};
    SystemParametersInfoW(SPI_GETANIMATION, sizeof(ai), &ai, 0);
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &client, 0);
    anim = ai.iMinAnimate;
    HANDLE st = CreateThread(nullptr, 0, sampler, nullptr, 0, nullptr);
    BeatEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    HANDLE bt = CreateThread(nullptr, 0, beat_thread, nullptr, 0, nullptr);
    WNDCLASSW c = {};
    c.lpfnWndProc = own_proc;
    c.hInstance = GetModuleHandleW(nullptr);
    c.lpszClassName = L"Q2qAnimProbe";
    c.hCursor = LoadCursorW(nullptr, (LPCWSTR)IDC_ARROW);
    RegisterClassW(&c);
    RECT wa;
    SystemParametersInfoW(SPI_GETWORKAREA, 0, &wa, 0);
    int ww = wa.right - wa.left, wh = wa.bottom - wa.top;
    Own = CreateWindowExW(0, c.lpszClassName, L"q2q anim probe", WS_OVERLAPPEDWINDOW | WS_VISIBLE, wa.left + ww / 10,
                          wa.top + wh / 10, ww * 6 / 10, wh / 2, nullptr, nullptr, c.hInstance, nullptr);
    SetForegroundWindow(Own);
    wait_pump(800);
    wchar_t dev[32] = L"?";
    primary_device(dev);
    DEVMODEW dm = {};
    dm.dmSize = sizeof(dm);
    EnumDisplaySettingsExW(dev, ENUM_CURRENT_SETTINGS, &dm, 0);
    jrow("{\"label\":\"%s\",\"op\":\"start\",\"pid\":%lu,\"qpc\":%lld,\"qpf\":%lld,\"up_ms\":%llu,\"refresh_ms\":%.3f,\"min_animate\":%d,"
         "\"client_anim\":%d,\"screen\":\"%lux%lu@%lu o%lu\",\"window\":%d,\"frames_seen\":%ld}",
         Label, GetCurrentProcessId(), qpc(), Freq.QuadPart, GetTickCount64(), RefreshPeriod ? qms(RefreshPeriod) : -1.0, anim,
         client, dm.dmPelsWidth, dm.dmPelsHeight, dm.dmDisplayFrequency, dm.dmDisplayOrientation, Own ? 1 : 0, NFrames);
    for (int i = 0; i < argc; ++i) {
        char op[160];
        strncpy_s(op, argv[i], _TRUNCATE);
        char *arg = strchr(op, ':');
        if (arg) *arg++ = 0;
        if (!strcmp(op, "wait")) op_window("wait", arg ? atoi(arg) : 3000, false);
        else if (!strcmp(op, "watch")) op_window("watch", arg ? atoi(arg) : 10000, true);
        else if (!strcmp(op, "own-min")) op_own(0);
        else if (!strcmp(op, "own-max")) op_own(1);
        else if (!strcmp(op, "own-drag")) op_drag();
        else if (!strcmp(op, "rot")) op_rot();
        else if ((!strcmp(op, "app-min") || !strcmp(op, "app-max") || !strcmp(op, "app-resp")) && arg) op_app(op, arg);
        else jrow("{\"label\":\"%s\",\"op\":\"%s\",\"error\":\"unknown op\"}", Label, argv[i]);
        wait_pump(400);
    }
    BeatOn = -1;
    SetEvent(BeatEvent);
    WaitForSingleObject(bt, 2000);
    SamplerRun = 0;
    WaitForSingleObject(st, 2000);
    jrow("{\"label\":\"%s\",\"op\":\"end\",\"up_ms\":%llu,\"frames_seen\":%ld,\"sampler_long_loops\":%ld,\"call_max_ms\":%.1f,\"call_fails\":%ld}",
         Label, GetTickCount64(), NFrames, NLoops, qms(CallMax), CallFails);
    DestroyWindow(Own);
    return 0;
}

/* ------------------------------------------------------------------ counters --------------------------------------- */
struct Ctr { const wchar_t *path; const char *key; PDH_HCOUNTER h; bool ok; };
static Ctr Ctrs[] = {
    {L"\\Processor Information(*)\\% Processor Time", "cpu"},
    {L"\\Processor Information(*)\\Processor Frequency", "mhz"},
    {L"\\Processor Information(*)\\% Processor Performance", "perf"},
    {L"\\Processor Information(*)\\% DPC Time", "dpc"},
    {L"\\Processor Information(*)\\% Interrupt Time", "isr"},
    {L"\\Processor Information(*)\\% C1 Time", "c1"},
    {L"\\Processor Information(*)\\% C2 Time", "c2"},
    {L"\\Processor Information(*)\\% C3 Time", "c3"},
    {L"\\Processor Information(*)\\Interrupts/sec", "ints"},
    {L"\\Memory\\Available MBytes", "avail_mb"},
    {L"\\Memory\\Committed Bytes", "commit"},
    {L"\\Memory\\Commit Limit", "commit_limit"},
    {L"\\Memory\\Pages Input/sec", "pages_in"},
    {L"\\Memory\\Page Reads/sec", "page_reads"},
    {L"\\Memory\\Pages Output/sec", "pages_out"},
    {L"\\Memory\\Page Faults/sec", "faults"},
    {L"\\Memory\\Cache Bytes", "cache"},
    {L"\\Memory\\Modified Page List Bytes", "modified"},
    {L"\\Memory\\Standby Cache Normal Priority Bytes", "standby"},
    {L"\\Paging File(_Total)\\% Usage", "pf_usage"},
    {L"\\PhysicalDisk(_Total)\\Disk Read Bytes/sec", "disk_r"},
    {L"\\PhysicalDisk(_Total)\\Disk Write Bytes/sec", "disk_w"},
    {L"\\PhysicalDisk(_Total)\\Avg. Disk sec/Transfer", "disk_lat"},
    {L"\\PhysicalDisk(_Total)\\Current Disk Queue Length", "disk_q"},
    {L"\\GPU Adapter Memory(*)\\Shared Usage", "gpu_shared"},
    {L"\\GPU Adapter Memory(*)\\Dedicated Usage", "gpu_dedicated"},
    {L"\\GPU Adapter Memory(*)\\Total Committed", "gpu_committed"},
    {L"\\GPU Engine(*)\\Utilization Percentage", "gpu_eng"},
    {L"\\GPU Process Memory(*)\\Shared Usage", "gpu_pmem"},
    {L"\\Thermal Zone Information(*)\\Temperature", "therm"},
    {L"\\Thermal Zone Information(*)\\% Passive Limit", "passive"},
    {L"\\System\\Processor Queue Length", "pq"},
    {L"\\System\\Context Switches/sec", "cs"},
    {L"\\Process(*)\\% Processor Time", "proc"},
};

static std::map<DWORD, std::string> PidNames;
static ULONGLONG PidNamesAt;
static const char *pid_name(DWORD pid)
{
    if (GetTickCount64() - PidNamesAt > 10000 || !PidNames.count(pid)) {
        PidNames.clear();
        PidNamesAt = GetTickCount64();
        HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
        PROCESSENTRY32W pe = {sizeof(pe)};
        if (snap != INVALID_HANDLE_VALUE) {
            for (BOOL ok = Process32FirstW(snap, &pe); ok; ok = Process32NextW(snap, &pe)) {
                char n[MAX_PATH];
                WideCharToMultiByte(CP_UTF8, 0, pe.szExeFile, -1, n, sizeof(n), nullptr, nullptr);
                PidNames[pe.th32ProcessID] = n;
            }
            CloseHandle(snap);
        }
    }
    auto it = PidNames.find(pid);
    return it == PidNames.end() ? "?" : it->second.c_str();
}

static void jesc(std::string &out, const wchar_t *w)
{
    char n[512];
    WideCharToMultiByte(CP_UTF8, 0, w, -1, n, sizeof(n), nullptr, nullptr);
    for (char *p = n; *p; ++p) { if (*p == '"' || *p == '\\') out += '\\'; out += *p; }
}

static int run_counters(DWORD secs, DWORD interval)
{
    PDH_HQUERY q = nullptr;
    if (PdhOpenQueryW(nullptr, 0, &q) != ERROR_SUCCESS) { jrow("{\"error\":\"PdhOpenQuery\"}"); return 3; }
    std::string bad;
    for (auto &c : Ctrs) {
        PDH_STATUS s = PdhAddEnglishCounterW(q, c.path, 0, &c.h);
        c.ok = s == ERROR_SUCCESS;
        if (!c.ok) { char b[64]; snprintf(b, sizeof(b), "%s%s=0x%08lx", bad.empty() ? "" : " ", c.key, (unsigned long)s); bad += b; }
    }
    jrow("{\"op\":\"counters-start\",\"up_ms\":%llu,\"interval_ms\":%lu,\"failed\":\"%s\"}", GetTickCount64(), interval, bad.c_str());
    PdhCollectQueryData(q);
    ULONGLONG end = GetTickCount64() + (ULONGLONG)secs * 1000;
    std::vector<BYTE> buf;
    while (GetTickCount64() < end) {
        Sleep(interval);
        if (PdhCollectQueryData(q) != ERROR_SUCCESS) continue;
        std::string line = "{\"up_ms\":" + std::to_string(GetTickCount64());
        for (auto &c : Ctrs) {
            if (!c.ok) continue;
            DWORD size = 0, count = 0;
            PDH_STATUS s = PdhGetFormattedCounterArrayW(c.h, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, nullptr);
            if (s != PDH_MORE_DATA) continue;
            buf.resize(size);
            auto *items = (PDH_FMT_COUNTERVALUE_ITEM_W *)buf.data();
            if (PdhGetFormattedCounterArrayW(c.h, PDH_FMT_DOUBLE | PDH_FMT_NOCAP100, &size, &count, items) != ERROR_SUCCESS) continue;
            char num[64];
            if (!strcmp(c.key, "gpu_eng")) {
                std::map<std::string, double> eng;
                std::map<DWORD, double> pid3d;
                for (DWORD i = 0; i < count; ++i) {
                    if (items[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
                    const wchar_t *n = items[i].szName, *e = wcsstr(n, L"engtype_");
                    char et[64] = "?";
                    if (e) WideCharToMultiByte(CP_UTF8, 0, e + 8, -1, et, sizeof(et), nullptr, nullptr);
                    eng[et] += items[i].FmtValue.doubleValue;
                    DWORD pid = 0;
                    if (!wcsncmp(n, L"pid_", 4)) pid = wcstoul(n + 4, nullptr, 10);
                    pid3d[pid] += items[i].FmtValue.doubleValue;
                }
                line += ",\"gpu_eng\":{";
                bool first = true;
                for (auto &kv : eng) { snprintf(num, sizeof(num), "%s\"%s\":%.1f", first ? "" : ",", kv.first.c_str(), kv.second); line += num; first = false; }
                line += "},\"gpu_top\":[";
                std::vector<std::pair<double, DWORD>> v;
                for (auto &kv : pid3d) if (kv.second > 0.5) v.push_back({kv.second, kv.first});
                std::sort(v.rbegin(), v.rend());
                for (size_t i = 0; i < v.size() && i < 5; ++i) {
                    snprintf(num, sizeof(num), "%s[\"%s\",%.1f]", i ? "," : "", pid_name(v[i].second), v[i].first);
                    line += num;
                }
                line += "]";
            } else if (!strcmp(c.key, "gpu_pmem") || !strcmp(c.key, "proc")) {
                std::vector<std::pair<double, std::wstring>> v;
                double total = 0;
                for (DWORD i = 0; i < count; ++i) {
                    if (items[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
                    std::wstring n = items[i].szName;
                    if (n == L"_Total" || n == L"Idle") continue;
                    total += items[i].FmtValue.doubleValue;
                    v.push_back({items[i].FmtValue.doubleValue, n});
                }
                std::sort(v.rbegin(), v.rend());
                bool pm = !strcmp(c.key, "gpu_pmem");
                snprintf(num, sizeof(num), ",\"%s_sum\":%.1f,\"%s\":[", c.key, pm ? total / 1048576.0 : total, c.key);
                line += num;
                for (size_t i = 0; i < v.size() && i < (size_t)(pm ? 6 : 8); ++i) {
                    std::string nm;
                    if (pm) {
                        DWORD pid = !wcsncmp(v[i].second.c_str(), L"pid_", 4) ? wcstoul(v[i].second.c_str() + 4, nullptr, 10) : 0;
                        nm = std::string(pid_name(pid)) + "#" + std::to_string(pid);
                    } else {
                        std::string t;
                        jesc(t, v[i].second.c_str());
                        nm = t;
                    }
                    snprintf(num, sizeof(num), "%s[\"", i ? "," : "");
                    line += num + nm;
                    snprintf(num, sizeof(num), "\",%.1f]", pm ? v[i].first / 1048576.0 : v[i].first);
                    line += num;
                }
                line += "]";
            } else {
                /* every instance; sorted by name ("0,0".."0,7" for the CPUs) */
                std::vector<std::pair<std::wstring, double>> v;
                for (DWORD i = 0; i < count; ++i) {
                    if (items[i].FmtValue.CStatus != PDH_CSTATUS_VALID_DATA && items[i].FmtValue.CStatus != PDH_CSTATUS_NEW_DATA) continue;
                    v.push_back({items[i].szName ? items[i].szName : L"", items[i].FmtValue.doubleValue});
                }
                std::sort(v.begin(), v.end());
                bool mb = !strcmp(c.key, "commit") || !strcmp(c.key, "commit_limit") || !strcmp(c.key, "cache") ||
                          !strcmp(c.key, "modified") || !strcmp(c.key, "standby") || !strncmp(c.key, "gpu_", 4) ||
                          !strncmp(c.key, "disk_r", 6) || !strncmp(c.key, "disk_w", 6);
                double scale = mb ? 1.0 / 1048576.0 : !strcmp(c.key, "disk_lat") ? 1000.0 : 1.0;
                if (v.size() == 1) { snprintf(num, sizeof(num), ",\"%s\":%.2f", c.key, v[0].second * scale); line += num; }
                else {
                    line += ",\"" + std::string(c.key) + "\":{";
                    for (size_t i = 0; i < v.size(); ++i) {
                        std::string nm;
                        jesc(nm, v[i].first.c_str());
                        snprintf(num, sizeof(num), "%s\"", i ? "," : "");
                        line += num + nm;
                        snprintf(num, sizeof(num), "\":%.2f", v[i].second * scale);
                        line += num;
                    }
                    line += "}";
                }
            }
        }
        line += "}";
        jrow("%s", line.c_str());
    }
    PdhCloseQuery(q);
    jrow("{\"op\":\"counters-end\",\"up_ms\":%llu}", GetTickCount64());
    return 0;
}

static volatile unsigned long long CanarySink;
static double canary_once(unsigned long long n)
{
    unsigned long long x = 0x9E3779B97F4A7C15ull;
    LONGLONG a = qpc();
    for (unsigned long long i = 0; i < n; ++i) x = x * 6364136223846793005ull + 1442695040888963407ull;
    LONGLONG b = qpc();
    CanarySink = x;
    return qms(b - a);
}

static int run_canary(DWORD secs, DWORD interval)
{
    /* one CPU per cluster of the SM8350 (0 = A55, 4 = A78, 7 = X1; the clusters share their clock): "cold" = the first loop
       on an idle-ish core (the clock the governor had: what a short UI burst gets), "warm" = best of 3 after 50 ms of spinning
       on that core (the clock the cluster can deliver now: thermal / power limits) */
    static const DWORD cpus[3] = {0, 4, 7};
    const unsigned long long n = 2000000ull;
    HANDLE th = GetCurrentThread();
    jrow("{\"op\":\"canary-start\",\"up_ms\":%llu,\"interval_ms\":%lu,\"cpus\":[0,4,7],\"iters\":%llu,\"version\":2}", GetTickCount64(), interval, n);
    ULONGLONG end = GetTickCount64() + (ULONGLONG)secs * 1000;
    while (GetTickCount64() < end) {
        std::string cold = "[", warm = "[";
        for (int i = 0; i < 3; ++i) {
            SetThreadAffinityMask(th, (DWORD_PTR)1 << cpus[i]);
            SetThreadPriority(th, THREAD_PRIORITY_TIME_CRITICAL);
            Sleep(0);
            double c = canary_once(n);
            LONGLONG spin = qpc() + Freq.QuadPart / 20;
            while (qpc() < spin) canary_once(20000);
            double best = 1e9;
            for (int r = 0; r < 3; ++r) { double t = canary_once(n); if (t < best) best = t; }
            SetThreadPriority(th, THREAD_PRIORITY_NORMAL);
            char num[32];
            snprintf(num, sizeof(num), "%s%.3f", i ? "," : "", c); cold += num;
            snprintf(num, sizeof(num), "%s%.3f", i ? "," : "", best); warm += num;
            Sleep(2);
        }
        jrow("{\"up_ms\":%llu,\"cold_ms\":%s],\"warm_ms\":%s]}", GetTickCount64(), cold.c_str(), warm.c_str());
        Sleep(interval);
    }
    jrow("{\"op\":\"canary-end\",\"up_ms\":%llu}", GetTickCount64());
    return 0;
}

static volatile LONG SpinStop;
static DWORD WINAPI spin_thread(LPVOID p)
{
    SetThreadAffinityMask(GetCurrentThread(), (DWORD_PTR)p);
    unsigned long long x = 1;
    while (!SpinStop) for (int i = 0; i < 100000; ++i) x = x * 6364136223846793005ull + 1442695040888963407ull;
    CanarySink = x;
    return 0;
}

static int run_spin(unsigned long long mask, DWORD secs)
{
    std::vector<HANDLE> th;
    for (int c = 0; c < 64; ++c)
        if (mask & (1ull << c)) th.push_back(CreateThread(nullptr, 0, spin_thread, (LPVOID)(DWORD_PTR)(1ull << c), 0, nullptr));
    jrow("{\"op\":\"spin-start\",\"up_ms\":%llu,\"mask\":\"0x%llx\",\"threads\":%zu,\"secs\":%lu}", GetTickCount64(), mask, th.size(), secs);
    Sleep(secs * 1000);
    SpinStop = 1;
    for (HANDLE h : th) { WaitForSingleObject(h, 5000); CloseHandle(h); }
    jrow("{\"op\":\"spin-end\",\"up_ms\":%llu,\"mask\":\"0x%llx\"}", GetTickCount64(), mask);
    return 0;
}

int main(int argc, char **argv)
{
    QueryPerformanceFrequency(&Freq);
    if (argc < 4) {
        fprintf(stderr, "usage: q2q_anim_probe ops <journal> <label> <op>... | counters|canary <journal> <seconds> [interval_ms]\n");
        return 2;
    }
    J = fopen(argv[2], "a");
    if (!J) return 5;
    if (!strcmp(argv[1], "counters")) {
        SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
        return run_counters((DWORD)atoi(argv[3]), argc > 4 ? (DWORD)atoi(argv[4]) : 1000);
    }
    if (!strcmp(argv[1], "spin")) return run_spin(strtoull(argv[3], nullptr, 16), argc > 4 ? (DWORD)atoi(argv[4]) : 30);
    if (!strcmp(argv[1], "canary")) return run_canary((DWORD)atoi(argv[3]), argc > 4 ? (DWORD)atoi(argv[4]) : 5000);
    if (!strcmp(argv[1], "ops") && argc >= 5) {
        strncpy_s(Label, argv[3], _TRUNCATE);
        return run_ops(argc - 4, argv + 4);
    }
    return 2;
}
