// q2q_treecall (2026-12-07, fingerprint path B): talk to a Qualcomm TrEE secure service from user mode (SYSTEM).
// The QcTrEE master device exposes the interface {05272f96-ad1a-4497-97c2-16b965b197b3}; a secure service is opened as
// <interface path>\{SERVICE-GUID} (the TrEE class extension creates one session per handle) and driven with the
// Windows trusted runtime IOCTLs (trustedrt.h): IOCTL_TR_SERVICE_QUERY and IOCTL_TR_EXECUTE_FUNCTION (TR_SERVICE_REQUEST).
// For a QcTrEE "SecureApp" service, FunctionCode 0 = send (request buffer -> TA command, response buffer <- TA reply).
// usage:
//   q2q_treecall list [IFACE-GUID]                       interface paths (default: the TrEE master interface)
//   q2q_treecall enum                                    IOCTL_TR_ENUMERATE_SERVICES on the master device
//   q2q_treecall query {SERVICE-GUID}                    open the service, IOCTL_TR_SERVICE_QUERY
//   q2q_treecall call {SERVICE-GUID} FUNC OUTLEN HEX...  open + query + execute FUNC with the input bytes (hex, spaces ok)
//   q2q_treecall callf {SERVICE-GUID} FUNC OUTLEN FILE   same with the input taken from a binary file
// Output: one line per step with the Win32 error, BytesWritten and the output bytes in hex.
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include <stdio.h>
#include <stdlib.h>
#include <string>
#include <vector>

#pragma comment(lib, "setupapi.lib")

#ifndef FILE_DEVICE_TRUST_ENV
#define FILE_DEVICE_TRUST_ENV 0x00000056
#endif
#define IOCTL_TR_SERVICE_QUERY CTL_CODE(FILE_DEVICE_TRUST_ENV, 0, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_TR_EXECUTE_FUNCTION CTL_CODE(FILE_DEVICE_TRUST_ENV, 1, METHOD_BUFFERED, FILE_WRITE_ACCESS)
#define IOCTL_TR_ENUMERATE_SERVICES CTL_CODE(FILE_DEVICE_TRUST_ENV, 2, METHOD_BUFFERED, FILE_ANY_ACCESS)

struct TR_INFO { ULONG InterfaceVersion, Major, Minor; };
struct TR_REQ {
    ULONG InterfaceVersion, Major, Minor, FunctionCode;
    ULONGLONG InputBuffer, InputBufferSize, OutputBuffer, OutputBufferSize;
};
struct TR_RSP { ULONG InterfaceVersion; ULONGLONG BytesWritten; };

static const GUID TREE_MASTER = { 0x05272f96, 0xad1a, 0x4497, { 0x97, 0xc2, 0x16, 0xb9, 0x65, 0xb1, 0x97, 0xb3 } };

static std::vector<std::wstring> Paths(const GUID &g)
{
    std::vector<std::wstring> out;
    HDEVINFO h = SetupDiGetClassDevsW(&g, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    if (h == INVALID_HANDLE_VALUE) return out;
    SP_DEVICE_INTERFACE_DATA d = { sizeof(d) };
    for (DWORD i = 0; SetupDiEnumDeviceInterfaces(h, NULL, &g, i, &d); i++) {
        DWORD need = 0;
        SetupDiGetDeviceInterfaceDetailW(h, &d, NULL, 0, &need, NULL);
        std::vector<BYTE> buf(need + 8);
        auto *det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)buf.data();
        det->cbSize = sizeof(*det);
        if (SetupDiGetDeviceInterfaceDetailW(h, &d, det, need, NULL, NULL)) out.push_back(det->DevicePath);
    }
    SetupDiDestroyDeviceInfoList(h);
    return out;
}

static void Hex(const char *tag, const BYTE *p, size_t n)
{
    printf("%s (%zu):", tag, n);
    for (size_t i = 0; i < n; i++) printf("%s%02x", (i % 32) ? " " : "\n  ", p[i]);
    printf("\n");
}

static HANDLE OpenService(const wchar_t *svc)
{
    // 2026-12-07 (fpc1): <master>\{GUID} gives 433 for every service. The phone's hive shows how services really appear: each
    // enabled service is a TrEE child PDO {4E815EE1-...}\{GUID} (WindowsTrustedRTProxy) that registers a device interface whose
    // class GUID is the service GUID itself. Open that interface first; the old path stays as a fallback.
    GUID sg;
    if (CLSIDFromString(svc, &sg) == S_OK) {
        auto own = Paths(sg);
        for (auto &q : own) {
            HANDLE f = CreateFileW(q.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
            printf("open %ls -> %s err %lu\n", q.c_str(), f == INVALID_HANDLE_VALUE ? "FAIL" : "ok", f == INVALID_HANDLE_VALUE ? GetLastError() : 0);
            if (f != INVALID_HANDLE_VALUE) return f;
        }
        if (own.empty()) printf("no device interface of class %ls (service not enumerated)\n", svc);
    }
    auto paths = Paths(TREE_MASTER);
    if (paths.empty()) { printf("no TrEE master interface\n"); return INVALID_HANDLE_VALUE; }
    std::wstring p = paths[0] + L"\\" + svc;
    HANDLE f = CreateFileW(p.c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    printf("open %ls -> %s err %lu\n", p.c_str(), f == INVALID_HANDLE_VALUE ? "FAIL" : "ok", f == INVALID_HANDLE_VALUE ? GetLastError() : 0);
    return f;
}

static bool Query(HANDLE f, TR_INFO *info)
{
    DWORD got = 0;
    memset(info, 0, sizeof(*info));
    BOOL ok = DeviceIoControl(f, IOCTL_TR_SERVICE_QUERY, NULL, 0, info, sizeof(*info), &got, NULL);
    printf("query ok=%d err=%lu got=%lu if=%lu ver=%lu.%lu\n", ok, ok ? 0 : GetLastError(), got, info->InterfaceVersion, info->Major, info->Minor);
    return ok != 0;
}

static int Call(const wchar_t *svc, ULONG func, size_t outlen, std::vector<BYTE> &in)
{
    HANDLE f = OpenService(svc);
    if (f == INVALID_HANDLE_VALUE) return 1;
    TR_INFO info;
    if (!Query(f, &info)) { info.InterfaceVersion = 1; info.Major = 1; info.Minor = 0; }
    std::vector<BYTE> out(outlen ? outlen : 1, 0);
    TR_REQ r = {};
    r.InterfaceVersion = info.InterfaceVersion ? info.InterfaceVersion : 1;
    r.Major = info.Major; r.Minor = info.Minor; r.FunctionCode = func;
    r.InputBuffer = (ULONGLONG)(ULONG_PTR)in.data(); r.InputBufferSize = in.size();
    r.OutputBuffer = (ULONGLONG)(ULONG_PTR)out.data(); r.OutputBufferSize = outlen;
    TR_RSP rsp = {};
    DWORD got = 0;
    ULONGLONG t0 = GetTickCount64();
    BOOL ok = DeviceIoControl(f, IOCTL_TR_EXECUTE_FUNCTION, &r, sizeof(r), &rsp, sizeof(rsp), &got, NULL);
    printf("execute func=0x%lx in=%zu out=%zu ok=%d err=%lu got=%lu written=%llu ms=%llu\n", func, in.size(), outlen, ok,
           ok ? 0 : GetLastError(), got, rsp.BytesWritten, GetTickCount64() - t0);
    Hex("out", out.data(), outlen);
    CloseHandle(f);
    return ok ? 0 : 2;
}

int wmain(int argc, wchar_t **argv)
{
    setvbuf(stdout, NULL, _IONBF, 0);
    if (argc < 2) { printf("usage: see source\n"); return 2; }
    std::wstring cmd = argv[1];
    if (cmd == L"list") {
        GUID g = TREE_MASTER;
        if (argc > 2 && CLSIDFromString(argv[2], &g) != S_OK) { printf("bad guid\n"); return 2; }
        for (auto &p : Paths(g)) printf("%ls\n", p.c_str());
        return 0;
    }
    if (cmd == L"enum") {
        auto paths = Paths(TREE_MASTER);
        if (paths.empty()) { printf("no master\n"); return 1; }
        HANDLE f = CreateFileW(paths[0].c_str(), GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
        printf("open master %s err %lu\n", f == INVALID_HANDLE_VALUE ? "FAIL" : "ok", f == INVALID_HANDLE_VALUE ? GetLastError() : 0);
        if (f == INVALID_HANDLE_VALUE) return 1;
        GUID g[128];
        DWORD got = 0;
        BOOL ok = DeviceIoControl(f, IOCTL_TR_ENUMERATE_SERVICES, NULL, 0, g, sizeof(g), &got, NULL);
        printf("enumerate ok=%d err=%lu got=%lu\n", ok, ok ? 0 : GetLastError(), got);
        for (DWORD i = 0; ok && i < got / sizeof(GUID); i++) {
            wchar_t s[64];
            StringFromGUID2(g[i], s, 64);
            printf("  %ls\n", s);
        }
        CloseHandle(f);
        return 0;
    }
    if (cmd == L"query" && argc > 2) {
        HANDLE f = OpenService(argv[2]);
        if (f == INVALID_HANDLE_VALUE) return 1;
        TR_INFO info;
        Query(f, &info);
        CloseHandle(f);
        return 0;
    }
    if ((cmd == L"call" || cmd == L"callf") && argc > 4) {
        ULONG func = wcstoul(argv[3], NULL, 0);
        size_t outlen = wcstoul(argv[4], NULL, 0);
        std::vector<BYTE> in;
        if (cmd == L"call") {
            for (int i = 5; i < argc; i++) {
                std::wstring s = argv[i];
                for (size_t k = 0; k + 1 < s.size(); k += 2) in.push_back((BYTE)wcstoul(s.substr(k, 2).c_str(), NULL, 16));
            }
        } else if (argc > 5) {
            FILE *fp = _wfopen(argv[5], L"rb");
            if (!fp) { printf("no input file\n"); return 2; }
            int c;
            while ((c = fgetc(fp)) != EOF) in.push_back((BYTE)c);
            fclose(fp);
        }
        return Call(argv[2], func, outlen, in);
    }
    printf("bad arguments\n");
    return 2;
}
