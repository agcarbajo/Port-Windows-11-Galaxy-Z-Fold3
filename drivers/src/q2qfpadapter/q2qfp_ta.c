/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp_ta (2026-12-07): see q2qfp_ta.h. */
#include <windows.h>
#include <setupapi.h>
#include <initguid.h>
#include "q2qfp_ta.h"

#ifndef FILE_DEVICE_TRUST_ENV
#define FILE_DEVICE_TRUST_ENV 0x00000056
#endif
#define IOCTL_TR_SERVICE_QUERY CTL_CODE(FILE_DEVICE_TRUST_ENV, 0, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_TR_EXECUTE_FUNCTION CTL_CODE(FILE_DEVICE_TRUST_ENV, 1, METHOD_BUFFERED, FILE_WRITE_ACCESS)

typedef struct { ULONG InterfaceVersion, Major, Minor; } TR_INFO;
typedef struct {
    ULONG InterfaceVersion, Major, Minor, FunctionCode;
    ULONGLONG InputBuffer, InputBufferSize, OutputBuffer, OutputBufferSize;
} TR_REQ;
typedef struct { ULONG InterfaceVersion; ULONGLONG BytesWritten; } TR_RSP;

DEFINE_GUID(Q2QFP_TREE_MASTER, 0x05272f96, 0xad1a, 0x4497, 0x97, 0xc2, 0x16, 0xb9, 0x65, 0xb1, 0x97, 0xb3);

/* 2026-12-07: the TA service is a TrEE child PDO ({4E815EE1-...}\{service}, WindowsTrustedRTProxy) whose device interface class
 * GUID is the service GUID itself (phone hive, DeviceClasses); <master>\{service} gave 433 in fpc1 and is only a fallback. */
DEFINE_GUID(Q2QFP_TA_SERVICE_GUID, 0x9f09da80, 0xd70d, 0x439c, 0xae, 0x8b, 0xfa, 0xb3, 0x82, 0x56, 0x2c, 0xb9);

static BOOL IfacePath(const GUID *g, WCHAR *out, DWORD cch)
{
    HDEVINFO h = SetupDiGetClassDevsW(g, NULL, NULL, DIGCF_DEVICEINTERFACE | DIGCF_PRESENT);
    SP_DEVICE_INTERFACE_DATA d;
    BOOL ok = FALSE;
    if (h == INVALID_HANDLE_VALUE) return FALSE;
    d.cbSize = sizeof(d);
    if (SetupDiEnumDeviceInterfaces(h, NULL, g, 0, &d)) {
        DWORD need = 0;
        SP_DEVICE_INTERFACE_DETAIL_DATA_W *det;
        SetupDiGetDeviceInterfaceDetailW(h, &d, NULL, 0, &need, NULL);
        det = (SP_DEVICE_INTERFACE_DETAIL_DATA_W *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, need + 8);
        if (det) {
            det->cbSize = sizeof(*det);
            if (SetupDiGetDeviceInterfaceDetailW(h, &d, det, need, NULL, NULL) && lstrlenW(det->DevicePath) + 64 < (int)cch) {
                lstrcpyW(out, det->DevicePath);
                ok = TRUE;
            }
            HeapFree(GetProcessHeap(), 0, det);
        }
    }
    SetupDiDestroyDeviceInfoList(h);
    return ok;
}

/* any secure app service by its GUID (2026-12-07: the HAT key chain also talks to authhat and skeymast) */
DWORD TaOpenGuid(Q2QFP_TA *ta, const GUID *g)
{
    WCHAR path[1024];
    TR_INFO info;
    DWORD got = 0;
    ZeroMemory(ta, sizeof(*ta));
    ta->Service = INVALID_HANDLE_VALUE;
    if (!IfacePath(g, path, ARRAYSIZE(path))) return ERROR_DEV_NOT_EXIST;
    ta->Service = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (ta->Service == INVALID_HANDLE_VALUE) return ta->LastError = GetLastError();
    ZeroMemory(&info, sizeof(info));
    if (DeviceIoControl(ta->Service, IOCTL_TR_SERVICE_QUERY, NULL, 0, &info, sizeof(info), &got, NULL)) {
        ta->InterfaceVersion = info.InterfaceVersion; ta->Major = info.Major; ta->Minor = info.Minor;
    } else { ta->InterfaceVersion = 1; ta->Major = 1; }
    return ERROR_SUCCESS;
}

DWORD TaOpen(Q2QFP_TA *ta)
{
    WCHAR path[1024];
    TR_INFO info;
    DWORD got = 0;
    ZeroMemory(ta, sizeof(*ta));
    ta->Service = INVALID_HANDLE_VALUE;
    if (IfacePath(&Q2QFP_TA_SERVICE_GUID, path, ARRAYSIZE(path)))
        ta->Service = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    if (ta->Service == INVALID_HANDLE_VALUE) {
        if (!IfacePath(&Q2QFP_TREE_MASTER, path, ARRAYSIZE(path))) return ERROR_DEV_NOT_EXIST;
        lstrcatW(path, L"\\");
        lstrcatW(path, Q2QFP_TA_SERVICE);
        ta->Service = CreateFileW(path, GENERIC_READ | GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, NULL, OPEN_EXISTING, 0, NULL);
    }
    if (ta->Service == INVALID_HANDLE_VALUE) return ta->LastError = GetLastError();
    ZeroMemory(&info, sizeof(info));
    if (DeviceIoControl(ta->Service, IOCTL_TR_SERVICE_QUERY, NULL, 0, &info, sizeof(info), &got, NULL)) {
        ta->InterfaceVersion = info.InterfaceVersion;
        ta->Major = info.Major;
        ta->Minor = info.Minor;
    } else {
        ta->InterfaceVersion = 1;
        ta->Major = 1;
    }
    return ERROR_SUCCESS;
}

VOID TaClose(Q2QFP_TA *ta)
{
    if (ta->Service != INVALID_HANDLE_VALUE && ta->Service) CloseHandle(ta->Service);
    ta->Service = INVALID_HANDLE_VALUE;
}

DWORD TaSend(Q2QFP_TA *ta, const VOID *req, DWORD reqLen, VOID *rsp, DWORD rspLen)
{
    TR_REQ r;
    TR_RSP o;
    DWORD got = 0;
    ZeroMemory(&r, sizeof(r));
    ZeroMemory(&o, sizeof(o));
    r.InterfaceVersion = ta->InterfaceVersion ? ta->InterfaceVersion : 1;
    r.Major = ta->Major;
    r.Minor = ta->Minor;
    r.FunctionCode = 0;
    r.InputBuffer = (ULONGLONG)(ULONG_PTR)req;
    r.InputBufferSize = reqLen;
    r.OutputBuffer = (ULONGLONG)(ULONG_PTR)rsp;
    r.OutputBufferSize = rspLen;
    if (!DeviceIoControl(ta->Service, IOCTL_TR_EXECUTE_FUNCTION, &r, sizeof(r), &o, sizeof(o), &got, NULL))
        return ta->LastError = GetLastError();
    ta->LastWritten = o.BytesWritten;
    return ERROR_SUCCESS;
}

DWORD TaTypeCheck(Q2QFP_TA *ta, ULONG type, ULONG *status, ULONG *result)
{
    ULONG req[16], rsp[16];
    DWORD e;
    ZeroMemory(req, sizeof(req));
    ZeroMemory(rsp, sizeof(rsp));
    req[0] = TA_TYPE_CHECK;
    req[1] = type;
    e = TaSend(ta, req, sizeof(req), rsp, sizeof(rsp));
    *status = rsp[0];
    *result = rsp[1];
    return e;
}
