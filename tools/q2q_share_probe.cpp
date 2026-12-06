// q2q_share_probe (2026-12-06, DWM GPU memory leak front): when does the kernel close an opened shared allocation on this driver?
// lk2/lk3: DWM's UMD destroys the Chromium surfaces it opened, but the KMD sees no DxgkDdiCloseAllocation until a device goes away,
// and a no-op RenderCb after the destroy (UMD v30 TOPAZ_DESTROYKICK) does not change that. This probe reproduces the pattern without
// DWM, with timed phases (>= 15 s apart, the KMD journal writes its DDI counts every ~10 s): a creator device makes N shared
// 2048x2048 BGRA textures, an opener (same process or a child process) opens and samples them, then releases them with
// different follow-ups. Each phase line carries the uptime in ms so it can be matched with the KMD journal (wddm_logger_uptime_ms).
//
// usage: q2q_share_probe.exe run <log> [n]       whole sequence (same-process and child-process openers, legacy and NT handles)
//        q2q_share_probe.exe child <log> <evbase> <h1,h2,...|nt:h1,h2,...>   (internal: the child opener)
#include <windows.h>
#include <d3d11_1.h>
#include <dxgi1_2.h>
#include <stdio.h>
#include <string>
#include <vector>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")

static FILE *g_log;
static void Log(const char *fmt, ...)
{
    char buf[1024];
    va_list ap;
    va_start(ap, fmt);
    _vsnprintf(buf, sizeof(buf) - 1, fmt, ap);
    va_end(ap);
    buf[sizeof(buf) - 1] = 0;
    unsigned long long up = GetTickCount64();
    fprintf(g_log, "%llu %s\n", up, buf);
    fflush(g_log);
    printf("%llu %s\n", up, buf);
}

static void Idle(DWORD ms) { Sleep(ms); }

struct Dev {
    ID3D11Device *d = nullptr;
    ID3D11DeviceContext *c = nullptr;
};

static IDXGIAdapter1 *PickAdapter()
{
    IDXGIFactory1 *f = nullptr;
    if (FAILED(CreateDXGIFactory1(__uuidof(IDXGIFactory1), (void **)&f))) return nullptr;
    IDXGIAdapter1 *a = nullptr, *pick = nullptr;
    for (UINT i = 0; f->EnumAdapters1(i, &a) != DXGI_ERROR_NOT_FOUND; ++i) {
        DXGI_ADAPTER_DESC1 d;
        a->GetDesc1(&d);
        if (!pick && d.VendorId != 0x1414) { pick = a; continue; }
        a->Release();
    }
    f->Release();
    return pick;
}

static bool MakeDev(Dev &dv, const char *who)
{
    IDXGIAdapter1 *a = PickAdapter();
    if (!a) { Log("%s: no hardware adapter", who); return false; }
    D3D_FEATURE_LEVEL want[] = {D3D_FEATURE_LEVEL_10_1, D3D_FEATURE_LEVEL_10_0}, got;
    HRESULT hr = D3D11CreateDevice(a, D3D_DRIVER_TYPE_UNKNOWN, nullptr, 0, want, 2, D3D11_SDK_VERSION, &dv.d, &got, &dv.c);
    a->Release();
    Log("%s: D3D11CreateDevice -> 0x%08lx fl 0x%x", who, (unsigned long)hr, (unsigned)got);
    return SUCCEEDED(hr);
}

static void FreeDev(Dev &dv, const char *who)
{
    if (dv.c) { dv.c->ClearState(); dv.c->Flush(); dv.c->Release(); }
    ULONG left = dv.d ? dv.d->Release() : 0;
    dv.c = nullptr; dv.d = nullptr;
    Log("%s: device released (refs left %lu)", who, left);
}

static D3D11_TEXTURE2D_DESC TexDesc(UINT misc)
{
    D3D11_TEXTURE2D_DESC t = {};
    t.Width = 2048; t.Height = 2048; t.MipLevels = 1; t.ArraySize = 1;
    t.Format = DXGI_FORMAT_B8G8R8A8_UNORM; t.SampleDesc.Count = 1; t.Usage = D3D11_USAGE_DEFAULT;
    t.BindFlags = D3D11_BIND_SHADER_RESOURCE | D3D11_BIND_RENDER_TARGET; t.MiscFlags = misc;
    return t;
}

// the opener's use of a surface: a copy into a local texture (DWM samples them; a copy is the simplest GPU read)
static void UseOpened(Dev &dv, std::vector<ID3D11Texture2D *> &opened, const char *who)
{
    D3D11_TEXTURE2D_DESC t = TexDesc(0);
    ID3D11Texture2D *local = nullptr;
    if (FAILED(dv.d->CreateTexture2D(&t, nullptr, &local))) { Log("%s: local texture failed", who); return; }
    for (auto *o : opened) if (o) dv.c->CopyResource(local, o);
    dv.c->Flush();
    local->Release();
    Log("%s: copied from %u opened surfaces", who, (unsigned)opened.size());
}

// a little unrelated work on the opener device after the release (does later work let the close through?)
static void OtherWork(Dev &dv, const char *who)
{
    D3D11_TEXTURE2D_DESC t = TexDesc(0);
    t.Width = t.Height = 256;
    ID3D11Texture2D *a = nullptr, *b = nullptr;
    dv.d->CreateTexture2D(&t, nullptr, &a);
    dv.d->CreateTexture2D(&t, nullptr, &b);
    ID3D11RenderTargetView *rtv = nullptr;
    if (a) dv.d->CreateRenderTargetView(a, nullptr, &rtv);
    const float col[4] = {0.2f, 0.4f, 0.6f, 1.f};
    for (int i = 0; i < 30; ++i) {
        if (rtv) dv.c->ClearRenderTargetView(rtv, col);
        if (a && b) dv.c->CopyResource(b, a);
        dv.c->Flush();
        Sleep(100);
    }
    if (rtv) rtv->Release();
    if (a) a->Release();
    if (b) b->Release();
    Log("%s: other work done (30 clears + copies + flushes over 3 s)", who);
}

static DWORD GAP = 16000;   // Q2Q_SHARE_GAP_MS overrides (host check only)

// one round: creator A makes n shared textures, opener B (same process) opens, uses, releases; follow-ups between phases
static void SameProcessRound(const char *tag, int n, bool nt)
{
    Dev A, B;
    Log("== round %s: same process, %d x 16 MB, %s handles", tag, n, nt ? "NT" : "legacy");
    if (!MakeDev(A, "A") || !MakeDev(B, "B")) { FreeDev(A, "A"); FreeDev(B, "B"); return; }
    std::vector<ID3D11Texture2D *> made(n, nullptr), opened(n, nullptr);
    std::vector<HANDLE> handles(n, nullptr);
    D3D11_TEXTURE2D_DESC t = TexDesc(nt ? (D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED) : D3D11_RESOURCE_MISC_SHARED);
    ID3D11Device1 *B1 = nullptr;
    if (nt) B.d->QueryInterface(__uuidof(ID3D11Device1), (void **)&B1);
    for (int i = 0; i < n; ++i) {
        HRESULT hr = A.d->CreateTexture2D(&t, nullptr, &made[i]);
        if (FAILED(hr)) { Log("%s: create %d -> 0x%08lx", tag, i, (unsigned long)hr); continue; }
        IDXGIResource1 *r = nullptr;
        if (nt) {
            if (SUCCEEDED(made[i]->QueryInterface(__uuidof(IDXGIResource1), (void **)&r))) {
                hr = r->CreateSharedHandle(nullptr, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handles[i]);
                r->Release();
            }
            if (FAILED(hr) || !B1) { Log("%s: NT handle %d -> 0x%08lx (B1 %p)", tag, i, (unsigned long)hr, B1); continue; }
            hr = B1->OpenSharedResource1(handles[i], __uuidof(ID3D11Texture2D), (void **)&opened[i]);
        } else {
            IDXGIResource *r0 = nullptr;
            if (SUCCEEDED(made[i]->QueryInterface(__uuidof(IDXGIResource), (void **)&r0))) { r0->GetSharedHandle(&handles[i]); r0->Release(); }
            hr = B.d->OpenSharedResource(handles[i], __uuidof(ID3D11Texture2D), (void **)&opened[i]);
        }
        if (FAILED(hr)) Log("%s: open %d -> 0x%08lx", tag, i, (unsigned long)hr);
    }
    const float col[4] = {1, 0, 0, 1};
    for (auto *m : made) if (m) { ID3D11RenderTargetView *v = nullptr; A.d->CreateRenderTargetView(m, nullptr, &v); if (v) { A.c->ClearRenderTargetView(v, col); v->Release(); } }
    A.c->Flush();
    UseOpened(B, opened, "B");
    Log("%s P1 created+opened %d (expect KMD open +%d, create +%d)", tag, n, n, n);
    Idle(GAP);
    for (auto *&o : opened) if (o) { o->Release(); o = nullptr; }
    B.c->ClearState(); B.c->Flush();
    Log("%s P2 opener released all + ClearState + Flush (a normal driver: close +%d now)", tag, n);
    Idle(GAP);
    OtherWork(B, "B");
    Log("%s P3 opener did other work after the release", tag);
    Idle(GAP);
    for (auto *&m : made) if (m) { m->Release(); m = nullptr; }
    if (nt) for (auto h : handles) if (h) CloseHandle(h);
    A.c->ClearState(); A.c->Flush();
    Log("%s P4 creator released all + Flush (destroy +%d expected once nothing holds them)", tag, n);
    Idle(GAP);
    if (B1) B1->Release();
    FreeDev(B, "B");
    Log("%s P5 opener device released", tag);
    Idle(GAP);
    FreeDev(A, "A");
    Log("%s P6 creator device released", tag);
    Idle(GAP);
}

static void ChildRound(const char *exe, const char *logPath, const char *tag, int n, bool nt)
{
    Dev A;
    Log("== round %s: child-process opener, %d x 16 MB, %s handles", tag, n, nt ? "NT" : "legacy");
    if (!MakeDev(A, "A")) return;
    std::vector<ID3D11Texture2D *> made(n, nullptr);
    std::vector<HANDLE> handles(n, nullptr);
    D3D11_TEXTURE2D_DESC t = TexDesc(nt ? (D3D11_RESOURCE_MISC_SHARED_NTHANDLE | D3D11_RESOURCE_MISC_SHARED) : D3D11_RESOURCE_MISC_SHARED);
    char evbase[64];
    sprintf(evbase, "Q2qShareProbe-%lu-%s", GetCurrentProcessId(), tag);
    std::string list = nt ? "nt:" : "";
    SECURITY_ATTRIBUTES sa = {sizeof(sa), nullptr, TRUE};
    for (int i = 0; i < n; ++i) {
        HRESULT hr = A.d->CreateTexture2D(&t, nullptr, &made[i]);
        if (FAILED(hr)) { Log("%s: create %d -> 0x%08lx", tag, i, (unsigned long)hr); continue; }
        if (nt) {
            IDXGIResource1 *r = nullptr;
            if (SUCCEEDED(made[i]->QueryInterface(__uuidof(IDXGIResource1), (void **)&r))) {
                hr = r->CreateSharedHandle(&sa, DXGI_SHARED_RESOURCE_READ | DXGI_SHARED_RESOURCE_WRITE, nullptr, &handles[i]);
                r->Release();
            }
        } else {
            IDXGIResource *r0 = nullptr;
            if (SUCCEEDED(made[i]->QueryInterface(__uuidof(IDXGIResource), (void **)&r0))) { r0->GetSharedHandle(&handles[i]); r0->Release(); }
        }
        char h[32];
        sprintf(h, "%llx,", (unsigned long long)(ULONG_PTR)handles[i]);
        list += h;
    }
    const float col[4] = {0, 1, 0, 1};
    for (auto *m : made) if (m) { ID3D11RenderTargetView *v = nullptr; A.d->CreateRenderTargetView(m, nullptr, &v); if (v) { A.c->ClearRenderTargetView(v, col); v->Release(); } }
    A.c->Flush();
    std::string evGo = std::string(evbase) + "-go", evDone = std::string(evbase) + "-done";
    HANDLE go = CreateEventA(nullptr, FALSE, FALSE, evGo.c_str()), done = CreateEventA(nullptr, FALSE, FALSE, evDone.c_str());
    char cmd[4096];
    _snprintf(cmd, sizeof(cmd) - 1, "\"%s\" child \"%s\" %s %s", exe, logPath, evbase, list.c_str());
    cmd[sizeof(cmd) - 1] = 0;
    STARTUPINFOA si = {sizeof(si)};
    PROCESS_INFORMATION pi = {};
    // NT handles are inherited (bInheritHandles TRUE) at the same values
    if (!CreateProcessA(nullptr, cmd, nullptr, nullptr, TRUE, 0, nullptr, nullptr, &si, &pi)) {
        Log("%s: child start failed %lu", tag, GetLastError());
    } else {
        // child: P1 open+use -> done; wait go -> P2 release -> done; wait go -> P3 other work -> done; wait go -> exit
        WaitForSingleObject(done, 60000);
        Log("%s P1 child opened %d (child pid %lu)", tag, n, pi.dwProcessId);
        Idle(GAP);
        SetEvent(go); WaitForSingleObject(done, 60000);
        Log("%s P2 child released all + ClearState + Flush", tag);
        Idle(GAP);
        SetEvent(go); WaitForSingleObject(done, 60000);
        Log("%s P3 child did other work after the release", tag);
        Idle(GAP);
        for (auto *&m : made) if (m) { m->Release(); m = nullptr; }
        A.c->ClearState(); A.c->Flush();
        Log("%s P4 creator released all + Flush (NT handles still open in the parent)", tag);
        Idle(GAP);
        SetEvent(go);
        WaitForSingleObject(pi.hProcess, 60000);
        Log("%s P5 child exited", tag);
        CloseHandle(pi.hProcess); CloseHandle(pi.hThread);
        Idle(GAP);
    }
    for (auto *&m : made) if (m) { m->Release(); m = nullptr; }
    if (nt) for (auto h : handles) if (h) CloseHandle(h);
    FreeDev(A, "A");
    Log("%s P6 creator device released", tag);
    Idle(GAP);
    CloseHandle(go); CloseHandle(done);
}

static int Child(const char *evbase, const char *list)
{
    std::string base(evbase);
    HANDLE go = OpenEventA(SYNCHRONIZE, FALSE, (base + "-go").c_str());
    HANDLE done = OpenEventA(EVENT_MODIFY_STATE, FALSE, (base + "-done").c_str());
    bool nt = strncmp(list, "nt:", 3) == 0;
    if (nt) list += 3;
    Dev B;
    if (!MakeDev(B, "child")) { if (done) SetEvent(done); return 1; }
    ID3D11Device1 *B1 = nullptr;
    if (nt) B.d->QueryInterface(__uuidof(ID3D11Device1), (void **)&B1);
    std::vector<ID3D11Texture2D *> opened;
    for (const char *p = list; *p;) {
        unsigned long long h = strtoull(p, (char **)&p, 16);
        if (*p == ',') ++p;
        ID3D11Texture2D *o = nullptr;
        HRESULT hr = nt ? (B1 ? B1->OpenSharedResource1((HANDLE)(ULONG_PTR)h, __uuidof(ID3D11Texture2D), (void **)&o) : E_NOINTERFACE)
                        : B.d->OpenSharedResource((HANDLE)(ULONG_PTR)h, __uuidof(ID3D11Texture2D), (void **)&o);
        if (FAILED(hr)) Log("child: open 0x%llx -> 0x%08lx", h, (unsigned long)hr);
        opened.push_back(o);
    }
    UseOpened(B, opened, "child");
    SetEvent(done);
    WaitForSingleObject(go, 120000);
    for (auto *&o : opened) if (o) { o->Release(); o = nullptr; }
    B.c->ClearState(); B.c->Flush();
    SetEvent(done);
    WaitForSingleObject(go, 120000);
    OtherWork(B, "child");
    SetEvent(done);
    WaitForSingleObject(go, 120000);
    if (B1) B1->Release();
    FreeDev(B, "child");
    return 0;
}

int main(int argc, char **argv)
{
    if (argc >= 3 && !strcmp(argv[1], "child") && argc >= 5) {
        g_log = fopen(argv[2], "a");
        if (!g_log) return 2;
        if (const char *g = getenv("Q2Q_SHARE_GAP_MS")) GAP = (DWORD)atoi(g);
        return Child(argv[3], argv[4]);
    }
    if (argc < 3 || strcmp(argv[1], "run")) {
        fprintf(stderr, "usage: q2q_share_probe run <log> [n]\n");
        return 2;
    }
    g_log = fopen(argv[2], "a");
    if (!g_log) return 2;
    if (const char *g = getenv("Q2Q_SHARE_GAP_MS")) GAP = (DWORD)atoi(g);
    int n = argc > 3 ? atoi(argv[3]) : 8;
    if (n < 1 || n > 32) n = 8;
    char exe[MAX_PATH];
    GetModuleFileNameA(nullptr, exe, MAX_PATH);
    Log("q2q_share_probe start pid %lu n %d", GetCurrentProcessId(), n);
    SameProcessRound("s-legacy", n, false);
    ChildRound(exe, argv[2], "c-legacy", n, false);
    ChildRound(exe, argv[2], "c-nt", n, true);
    Log("q2q_share_probe end");
    return 0;
}
