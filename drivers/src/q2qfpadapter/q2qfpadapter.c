/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfpadapter 0.1.0 (2026-12-07): Windows Biometric Framework sensor + engine adapter of the Galaxy Z Fold3 side
 * fingerprint sensor (Goodix GW36T1). Capture, template creation and matching run inside the Samsung trusted app
 * securefp (TrustZone), reached through QcTrEE (q2qfp_ta.c); this DLL only drives the TA command sequence, waits for
 * the sensor interrupt through the q2qfp WBDI driver, and keeps the TA data that must live outside TrustZone
 * (C:\ProgramData\q2qfp: the TA metadata blob and the index -> Windows identity map). Templates in the WinBio database
 * (Microsoft storage adapter) are small records {magic, TA biometric index}; the real templates stay wrapped by the TA.
 * Every step is logged to C:\ProgramData\q2qfp\adapter.log.
 * Interface versions: sensor 3.0, engine 3.0 (required since Windows 10; NTDDI_WINTHRESHOLD view of winbio_adapter.h).
 */
#define NTDDI_VERSION 0x0A000000
#define _WIN32_WINNT 0x0A00
#include <windows.h>
#ifndef ARGUMENT_PRESENT
#define ARGUMENT_PRESENT(p) ((p) != NULL)
#endif
#include <winbio_adapter.h>
#include <winbio_ioctl.h>
#include <stdio.h>
#include <stdarg.h>
#include "q2qfp_ta.h"
#include "q2qfp_flow.h"
#include "../q2qfp/q2qfp_ioctl.h"

/* ---------------------------------------------------------------- sensor adapter */
typedef struct _WINIBIO_SENSOR_CONTEXT {
    OVERLAPPED Overlapped;
    BYTE Capture[64];
    WINBIO_BIR_PURPOSE Purpose;
    BOOL Armed;
    HRESULT LastResult;
} SENSOR_CTX;

static HRESULT WINAPI SensorAttach(PWINBIO_PIPELINE p)
{
    SENSOR_CTX *c = (SENSOR_CTX *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(SENSOR_CTX));
    if (!c) return E_OUTOFMEMORY;
    c->Overlapped.hEvent = CreateEventW(NULL, TRUE, FALSE, NULL);
    if (!c->Overlapped.hEvent) { HeapFree(GetProcessHeap(), 0, c); return E_OUTOFMEMORY; }
    p->SensorContext = c;
    FlowLog("sensor attach handle %p", p->SensorHandle);
    return FlowAttach(p->SensorHandle);
}

static HRESULT WINAPI SensorDetach(PWINBIO_PIPELINE p)
{
    SENSOR_CTX *c = p->SensorContext;
    FlowAbort();
    FlowLog("sensor detach");
    if (c) {
        if (c->Overlapped.hEvent) CloseHandle(c->Overlapped.hEvent);
        HeapFree(GetProcessHeap(), 0, c);
        p->SensorContext = NULL;
    }
    FlowDetach();
    return S_OK;
}

static HRESULT WINAPI SensorClearContext(PWINBIO_PIPELINE p)
{
    SENSOR_CTX *c = p->SensorContext;
    FlowAbort();
    if (c) { c->Armed = FALSE; c->LastResult = S_OK; }
    return S_OK;
}

static HRESULT WINAPI SensorQueryStatus(PWINBIO_PIPELINE p, PWINBIO_SENSOR_STATUS s)
{
    UNREFERENCED_PARAMETER(p);
    *s = FlowReady() ? WINBIO_SENSOR_READY : WINBIO_SENSOR_FAILURE;
    return S_OK;
}

static HRESULT WINAPI SensorReset(PWINBIO_PIPELINE p) { UNREFERENCED_PARAMETER(p); FlowLog("sensor reset"); return S_OK; }
static HRESULT WINAPI SensorSetMode(PWINBIO_PIPELINE p, WINBIO_SENSOR_MODE m) { UNREFERENCED_PARAMETER(p); FlowLog("sensor mode %lu", m); return S_OK; }
static HRESULT WINAPI SensorSetIndicator(PWINBIO_PIPELINE p, WINBIO_INDICATOR_STATUS s) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(s); return WINBIO_E_INVALID_CONTROL_CODE; }
static HRESULT WINAPI SensorGetIndicator(PWINBIO_PIPELINE p, PWINBIO_INDICATOR_STATUS s) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(s); return WINBIO_E_INVALID_CONTROL_CODE; }

/* Arm the TA for the purpose (it programs finger detection and asks for the interrupt), then wait for the interrupt
 * through IOCTL_BIOMETRIC_CAPTURE_DATA on the WBDI device (overlapped; the framework waits on the event). */
static HRESULT WINAPI SensorStartCapture(PWINBIO_PIPELINE p, WINBIO_BIR_PURPOSE purpose, LPOVERLAPPED *ov)
{
    SENSOR_CTX *c = p->SensorContext;
    WINBIO_CAPTURE_PARAMETERS prm;
    HRESULT hr;
    if (!c) return E_UNEXPECTED;
    *ov = NULL;
    c->Purpose = purpose;
    hr = FlowArm(purpose);
    FlowLog("start capture purpose 0x%x arm hr 0x%08lx", purpose, hr);
    if (FAILED(hr)) return hr;
    c->Armed = TRUE;
    ZeroMemory(&prm, sizeof(prm));
    prm.PayloadSize = sizeof(prm);
    prm.Purpose = purpose;
    prm.Format.Owner = Q2QFP_FORMAT_OWNER;
    prm.Format.Type = Q2QFP_FORMAT_TYPE;
    ResetEvent(c->Overlapped.hEvent);
    if (!DeviceIoControl(p->SensorHandle, IOCTL_BIOMETRIC_CAPTURE_DATA, &prm, sizeof(prm), c->Capture, sizeof(c->Capture), NULL, &c->Overlapped)) {
        DWORD e = GetLastError();
        if (e != ERROR_IO_PENDING) { FlowLog("capture ioctl error %lu", e); return HRESULT_FROM_WIN32(e); }
    }
    *ov = &c->Overlapped;
    return S_OK;
}

static HRESULT WINAPI SensorFinishCapture(PWINBIO_PIPELINE p, PWINBIO_REJECT_DETAIL reject)
{
    SENSOR_CTX *c = p->SensorContext;
    DWORD got = 0;
    HRESULT hr;
    *reject = 0;
    if (!c || !c->Armed) return WINBIO_E_INVALID_DEVICE_STATE;
    /* 0.3.9: never block without limit: wait in 200 ms steps and give up the capture when WinBio cancels / detaches or the
     * service is stopping (dst1: a stop with a pending capture never reached SensorCancel) */
    while (!GetOverlappedResultEx(p->SensorHandle, &c->Overlapped, &got, 200, FALSE)) {
        DWORD e = GetLastError();
        if (e == WAIT_TIMEOUT || e == ERROR_IO_INCOMPLETE) {
            if (FlowStopping()) {
                FlowLog("capture wait: service stopping or cancel: capture cancelled");
                CancelIoEx(p->SensorHandle, &c->Overlapped);
                GetOverlappedResult(p->SensorHandle, &c->Overlapped, &got, TRUE);
                c->Armed = FALSE;
                FlowCancel();
                return WINBIO_E_CANCELED;
            }
            continue;
        }
        FlowLog("capture wait error %lu", e);
        c->Armed = FALSE;
        FlowCancel();
        return e == ERROR_OPERATION_ABORTED ? WINBIO_E_CANCELED : HRESULT_FROM_WIN32(e);
    }
    c->Armed = FALSE;
    hr = FlowFinish(c->Purpose, reject);       /* the TA captures and processes the image (and matches, for identify) */
    c->LastResult = hr;
    FlowLog("finish capture hr 0x%08lx reject 0x%lx", hr, *reject);
    return hr;
}

static HRESULT WINAPI SensorExportData(PWINBIO_PIPELINE p, PWINBIO_BIR *buf, PSIZE_T size)
{
    UNREFERENCED_PARAMETER(p);
    *buf = NULL; *size = 0;
    return WINBIO_E_NO_CAPTURE_DATA;
}

static HRESULT WINAPI SensorCancel(PWINBIO_PIPELINE p)
{
    FlowAbort();
    FlowLog("sensor cancel");
    if (p->SensorHandle && p->SensorHandle != INVALID_HANDLE_VALUE) CancelIoEx(p->SensorHandle, NULL);
    FlowCancel();
    return S_OK;
}

static HRESULT WINAPI SensorPushData(PWINBIO_PIPELINE p, WINBIO_BIR_PURPOSE purpose, WINBIO_BIR_DATA_FLAGS flags, PWINBIO_REJECT_DETAIL reject)
{
    SENSOR_CTX *c = p->SensorContext;
    struct { WINBIO_BIR Bir; BYTE Marker[8]; } sample;
    UNREFERENCED_PARAMETER(flags);
    *reject = 0;
    if (!c) return E_UNEXPECTED;
    if (FAILED(c->LastResult)) return c->LastResult;
    ZeroMemory(&sample, sizeof(sample));
    sample.Bir.StandardDataBlock.Offset = sizeof(WINBIO_BIR);
    sample.Bir.StandardDataBlock.Size = 8;
    CopyMemory(sample.Marker, "Q2QFPTZ", 8);
    return p->EngineInterface->AcceptSampleData(p, &sample.Bir, sizeof(sample), purpose, reject);
}

static HRESULT WINAPI SensorControl(PWINBIO_PIPELINE p, ULONG code, PUCHAR in, SIZE_T inSize, PUCHAR out, SIZE_T outSize, PSIZE_T outData, PULONG status)
{
    UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(code); UNREFERENCED_PARAMETER(in); UNREFERENCED_PARAMETER(inSize);
    UNREFERENCED_PARAMETER(out); UNREFERENCED_PARAMETER(outSize);
    *outData = 0; *status = 0;
    return WINBIO_E_INVALID_CONTROL_CODE;
}

static HRESULT WINAPI SensorPower(PWINBIO_PIPELINE p, ULONG ev) { UNREFERENCED_PARAMETER(p); FlowLog("sensor power event %lu", ev); return S_OK; }

static HRESULT WINAPI SensorPipeline(PWINBIO_PIPELINE p) { UNREFERENCED_PARAMETER(p); return S_OK; }
static HRESULT WINAPI SensorActivate(PWINBIO_PIPELINE p) { UNREFERENCED_PARAMETER(p); FlowLog("sensor activate"); return S_OK; }
static HRESULT WINAPI SensorDeactivate(PWINBIO_PIPELINE p) { UNREFERENCED_PARAMETER(p); FlowAbort(); FlowLog("sensor deactivate"); return S_OK; }
static HRESULT WINAPI SensorExtendedInfo(PWINBIO_PIPELINE p, PWINBIO_EXTENDED_SENSOR_INFO info, SIZE_T size)
{
    UNREFERENCED_PARAMETER(p);
    if (size < sizeof(*info)) return E_INVALIDARG;
    ZeroMemory(info, size);
    info->GenericSensorCapabilities = WINBIO_CAPABILITY_SENSOR;
    info->Factor = WINBIO_TYPE_FINGERPRINT;
    return S_OK;
}
static HRESULT WINAPI SensorCalFormats(PWINBIO_PIPELINE p, PWINBIO_UUID arr, SIZE_T size, PSIZE_T count)
{
    UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(arr); UNREFERENCED_PARAMETER(size);
    *count = 0;
    /* 2026-12-07 fpw2: WINBIO_E_UNSUPPORTED_PROPERTY here made WbioSrvc abort the calibration protocol (events 1112 + 1109
     * 0x8009803C, 0 units); E_NOTIMPL is what the service's own wrappers return for 'no calibration'. Same for the rest. */
    return E_NOTIMPL;
}
static HRESULT WINAPI SensorSetCalFormat(PWINBIO_PIPELINE p, PWINBIO_UUID f) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(f); return E_NOTIMPL; }
static HRESULT WINAPI SensorAcceptCal(PWINBIO_PIPELINE p, PUCHAR b, SIZE_T s) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(s); return E_NOTIMPL; }

static WINBIO_SENSOR_INTERFACE SensorInterface = {
    WINBIO_SENSOR_INTERFACE_VERSION_3, WINBIO_ADAPTER_TYPE_SENSOR, sizeof(WINBIO_SENSOR_INTERFACE),
    { 0x6b1d3c5e, 0x7a2f, 0x4d61, { 0x9b, 0x3a, 0x51, 0x0c, 0x2e, 0x8d, 0x44, 0x10 } },
    SensorAttach, SensorDetach, SensorClearContext, SensorQueryStatus, SensorReset, SensorSetMode, SensorSetIndicator,
    SensorGetIndicator, SensorStartCapture, SensorFinishCapture, SensorExportData, SensorCancel, SensorPushData,
    SensorControl, SensorControl, SensorPower,
    SensorPipeline, SensorPipeline, SensorActivate, SensorDeactivate, SensorExtendedInfo, SensorCalFormats, SensorSetCalFormat,
    SensorAcceptCal
};

HRESULT WINAPI WbioQuerySensorInterface(PWINBIO_SENSOR_INTERFACE *iface)
{
    *iface = &SensorInterface;
    return S_OK;
}

/* ---------------------------------------------------------------- engine adapter */
typedef struct _WINIBIO_ENGINE_CONTEXT {
    BOOL Enrolling;
    BOOL HaveSample;
    BYTE Record[64];
} ENGINE_CTX;

static HRESULT WINAPI EngineAttach(PWINBIO_PIPELINE p)
{
    ENGINE_CTX *c = (ENGINE_CTX *)HeapAlloc(GetProcessHeap(), HEAP_ZERO_MEMORY, sizeof(ENGINE_CTX));
    if (!c) return E_OUTOFMEMORY;
    p->EngineContext = c;
    FlowLog("engine attach");
    return S_OK;
}

static HRESULT WINAPI EngineDetach(PWINBIO_PIPELINE p)
{
    FlowAbort();
    if (p->EngineContext) HeapFree(GetProcessHeap(), 0, p->EngineContext);
    p->EngineContext = NULL;
    return S_OK;
}

static HRESULT WINAPI EngineClearContext(PWINBIO_PIPELINE p)
{
    ENGINE_CTX *c = p->EngineContext;
    if (c) c->HaveSample = FALSE;
    return S_OK;
}

static HRESULT WINAPI EngineQueryFormat(PWINBIO_PIPELINE p, PWINBIO_REGISTERED_FORMAT std, PWINBIO_UUID vendor)
{
    UNREFERENCED_PARAMETER(p);
    std->Owner = Q2QFP_FORMAT_OWNER;
    std->Type = Q2QFP_FORMAT_TYPE;
    ZeroMemory(vendor, sizeof(*vendor));
    return S_OK;
}

static HRESULT WINAPI EngineQueryIndexSize(PWINBIO_PIPELINE p, PSIZE_T n) { UNREFERENCED_PARAMETER(p); *n = 0; return S_OK; }
static HRESULT WINAPI EngineQueryHash(PWINBIO_PIPELINE p, PSIZE_T count, PSIZE_T size, PUCHAR *buf)
{
    UNREFERENCED_PARAMETER(p);
    *count = 0; *size = 0; *buf = NULL;
    return E_NOTIMPL;
}
static HRESULT WINAPI EngineSetHash(PWINBIO_PIPELINE p, SIZE_T size, PUCHAR buf) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(size); UNREFERENCED_PARAMETER(buf); return E_NOTIMPL; }
static HRESULT WINAPI EngineSampleHint(PWINBIO_PIPELINE p, PSIZE_T hint) { UNREFERENCED_PARAMETER(p); *hint = FlowEnrollSamplesHint(); return S_OK; }

static HRESULT WINAPI EngineAcceptSample(PWINBIO_PIPELINE p, PWINBIO_BIR bir, SIZE_T size, WINBIO_BIR_PURPOSE purpose, PWINBIO_REJECT_DETAIL reject)
{
    ENGINE_CTX *c = p->EngineContext;
    UNREFERENCED_PARAMETER(bir); UNREFERENCED_PARAMETER(size); UNREFERENCED_PARAMETER(purpose);
    *reject = 0;
    if (!c) return E_UNEXPECTED;
    c->HaveSample = TRUE;
    return S_OK;
}

static HRESULT WINAPI EngineExport(PWINBIO_PIPELINE p, WINBIO_BIR_DATA_FLAGS f, PWINBIO_BIR *buf, PSIZE_T size)
{
    UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(f);
    *buf = NULL; *size = 0;
    return WINBIO_E_DATA_PROTECTION_FAILURE;
}

/* identity of the last TA match (FlowFinish(identify) stored the TA biometric index; the map file gives the identity) */
static HRESULT MatchedIdentity(PWINBIO_IDENTITY id, PWINBIO_BIOMETRIC_SUBTYPE sub)
{
    LONG idx = FlowLastMatch();
    if (idx < 0) return WINBIO_E_UNKNOWN_ID;
    return FlowIdentityForIndex(idx, id, sub) ? S_OK : WINBIO_E_UNKNOWN_ID;
}

static HRESULT WINAPI EngineVerify(PWINBIO_PIPELINE p, PWINBIO_IDENTITY id, WINBIO_BIOMETRIC_SUBTYPE sub, PBOOLEAN match,
                                   PUCHAR *payload, PSIZE_T payloadSize, PUCHAR *hash, PSIZE_T hashSize, PWINBIO_REJECT_DETAIL reject)
{
    WINBIO_IDENTITY got;
    WINBIO_BIOMETRIC_SUBTYPE gotSub = 0;
    HRESULT hr;
    UNREFERENCED_PARAMETER(p);
    *match = FALSE; *payload = NULL; *payloadSize = 0; *hash = NULL; *hashSize = 0; *reject = 0;
    hr = MatchedIdentity(&got, &gotSub);
    FlowLog("engine verify: match hr 0x%08lx", hr);
    if (FAILED(hr)) return WINBIO_E_NO_MATCH;
    if (got.Type != id->Type || memcmp(&got.Value, &id->Value, sizeof(got.Value)) || (sub != WINBIO_SUBTYPE_ANY && sub != gotSub))
        return WINBIO_E_NO_MATCH;
    *match = TRUE;
    return S_OK;
}

static HRESULT WINAPI EngineIdentify(PWINBIO_PIPELINE p, PWINBIO_IDENTITY id, PWINBIO_BIOMETRIC_SUBTYPE sub,
                                     PUCHAR *payload, PSIZE_T payloadSize, PUCHAR *hash, PSIZE_T hashSize, PWINBIO_REJECT_DETAIL reject)
{
    HRESULT hr;
    UNREFERENCED_PARAMETER(p);
    *payload = NULL; *payloadSize = 0; *hash = NULL; *hashSize = 0; *reject = 0;
    ZeroMemory(id, sizeof(*id));
    id->Type = WINBIO_ID_TYPE_NULL;
    *sub = WINBIO_SUBTYPE_NO_INFORMATION;
    hr = MatchedIdentity(id, sub);
    FlowLog("engine identify: hr 0x%08lx", hr);
    return hr;
}

static HRESULT WINAPI EngineCreateEnrollment(PWINBIO_PIPELINE p)
{
    ENGINE_CTX *c = p->EngineContext;
    FlowLog("engine create enrollment");
    if (!c) return E_UNEXPECTED;
    c->Enrolling = TRUE;
    return FlowEnrollBegin();
}

static HRESULT WINAPI EngineUpdateEnrollment(PWINBIO_PIPELINE p, PWINBIO_REJECT_DETAIL reject)
{
    ENGINE_CTX *c = p->EngineContext;
    *reject = 0;
    if (!c || !c->Enrolling) return WINBIO_E_INVALID_DEVICE_STATE;
    if (!c->HaveSample) return WINBIO_E_NO_CAPTURE_DATA;
    c->HaveSample = FALSE;
    return FlowEnrollStatus(reject);           /* WINBIO_I_MORE_DATA until the TA reports 100 % */
}

static HRESULT WINAPI EngineEnrollmentStatus(PWINBIO_PIPELINE p, PWINBIO_REJECT_DETAIL reject)
{
    ENGINE_CTX *c = p->EngineContext;
    *reject = 0;
    if (!c || !c->Enrolling) return WINBIO_E_INVALID_DEVICE_STATE;
    return FlowEnrollStatus(reject);
}

static HRESULT WINAPI EngineEnrollmentHash(PWINBIO_PIPELINE p, PUCHAR *hash, PSIZE_T size)
{
    UNREFERENCED_PARAMETER(p);
    *hash = NULL; *size = 0;
    return E_NOTIMPL;
}

static HRESULT WINAPI EngineCheckDuplicate(PWINBIO_PIPELINE p, PWINBIO_IDENTITY id, PWINBIO_BIOMETRIC_SUBTYPE sub, PBOOLEAN dup)
{
    UNREFERENCED_PARAMETER(p);
    ZeroMemory(id, sizeof(*id));
    id->Type = WINBIO_ID_TYPE_NULL;
    *sub = WINBIO_SUBTYPE_NO_INFORMATION;
    *dup = FALSE;
    return S_OK;
}

static HRESULT WINAPI EngineCommitEnrollment(PWINBIO_PIPELINE p, PWINBIO_IDENTITY id, WINBIO_BIOMETRIC_SUBTYPE sub, PUCHAR payload, SIZE_T payloadSize)
{
    ENGINE_CTX *c = p->EngineContext;
    WINBIO_STORAGE_RECORD rec;
    LONG idx = -1;
    HRESULT hr;
    UNREFERENCED_PARAMETER(payload); UNREFERENCED_PARAMETER(payloadSize);
    if (!c || !c->Enrolling) return WINBIO_E_INVALID_DEVICE_STATE;
    hr = FlowEnrollCommit(id, sub, &idx);        /* enroll_final + metadata saved + index map entry */
    FlowLog("engine commit: hr 0x%08lx index %ld", hr, idx);
    if (FAILED(hr)) return hr;
    c->Enrolling = FALSE;
    ZeroMemory(c->Record, sizeof(c->Record));
    CopyMemory(c->Record, "Q2QFPTA1", 8);
    *(LONG *)(c->Record + 8) = idx;
    ZeroMemory(&rec, sizeof(rec));
    rec.Identity = id;
    rec.SubFactor = sub;
    rec.TemplateBlob = c->Record;
    rec.TemplateBlobSize = 16;
    hr = p->StorageInterface->AddRecord(p, &rec);
    FlowLog("storage add record hr 0x%08lx", hr);
    return hr;
}

static HRESULT WINAPI EngineDiscardEnrollment(PWINBIO_PIPELINE p)
{
    ENGINE_CTX *c = p->EngineContext;
    FlowLog("engine discard enrollment");
    if (c) c->Enrolling = FALSE;
    FlowCancel();
    return S_OK;
}

static HRESULT WINAPI EngineControl(PWINBIO_PIPELINE p, ULONG code, PUCHAR in, SIZE_T inSize, PUCHAR out, SIZE_T outSize, PSIZE_T outData, PULONG status)
{
    UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(code); UNREFERENCED_PARAMETER(in); UNREFERENCED_PARAMETER(inSize);
    UNREFERENCED_PARAMETER(out); UNREFERENCED_PARAMETER(outSize);
    *outData = 0; *status = 0;
    return WINBIO_E_INVALID_CONTROL_CODE;
}

static HRESULT WINAPI EnginePower(PWINBIO_PIPELINE p, ULONG ev) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(ev); return S_OK; }
static HRESULT WINAPI EngineReserved1(PWINBIO_PIPELINE p, PWINBIO_IDENTITY id) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(id); return E_NOTIMPL; }

static HRESULT WINAPI EnginePipeline(PWINBIO_PIPELINE p) { UNREFERENCED_PARAMETER(p); return S_OK; }
static HRESULT WINAPI EngineActivate(PWINBIO_PIPELINE p) { UNREFERENCED_PARAMETER(p); return S_OK; }
static HRESULT WINAPI EngineExtendedInfo(PWINBIO_PIPELINE p, PWINBIO_EXTENDED_ENGINE_INFO info, SIZE_T size)
{
    UNREFERENCED_PARAMETER(p);
    if (size < sizeof(*info)) return E_INVALIDARG;
    ZeroMemory(info, size);
    info->Factor = WINBIO_TYPE_FINGERPRINT;
    info->Specific.Fingerprint.EnrollmentRequirements.GeneralSamples = (ULONG)FlowEnrollSamplesHint();
    return S_OK;
}
static HRESULT WINAPI EngineIdentifyAll(PWINBIO_PIPELINE p, PSIZE_T count, PWINBIO_PRESENCE *arr)
{
    UNREFERENCED_PARAMETER(p);
    *count = 0; *arr = NULL;
    return E_NOTIMPL;
}
static HRESULT WINAPI EngineSetSelector(PWINBIO_PIPELINE p, ULONGLONG v) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(v); return E_NOTIMPL; }
static HRESULT WINAPI EngineSetEnrollParams(PWINBIO_PIPELINE p, PWINBIO_EXTENDED_ENROLLMENT_PARAMETERS prm) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(prm); return S_OK; }
static HRESULT WINAPI EngineExtEnrollStatus(PWINBIO_PIPELINE p, PWINBIO_EXTENDED_ENROLLMENT_STATUS st, SIZE_T size)
{
    WINBIO_REJECT_DETAIL r = 0;
    UNREFERENCED_PARAMETER(p);
    if (size < sizeof(*st)) return E_INVALIDARG;
    ZeroMemory(st, size);
    st->TemplateStatus = FlowEnrollStatus(&r);
    st->RejectDetail = r;
    st->PercentComplete = FlowEnrollPercent();
    st->Factor = WINBIO_TYPE_FINGERPRINT;
    st->Specific.Fingerprint.GeneralSamples = (ULONG)FlowEnrollSamplesHint();
    return S_OK;
}
static HRESULT WINAPI EngineRefresh(PWINBIO_PIPELINE p) { UNREFERENCED_PARAMETER(p); return S_OK; }
static HRESULT WINAPI EngineSelectCal(PWINBIO_PIPELINE p, PWINBIO_UUID arr, SIZE_T n, PWINBIO_UUID sel, PSIZE_T max)
{
    UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(arr); UNREFERENCED_PARAMETER(n); UNREFERENCED_PARAMETER(sel);
    *max = 0;
    return E_NOTIMPL;
}
static HRESULT WINAPI EngineQueryCal(PWINBIO_PIPELINE p, PBOOLEAN discard, PUCHAR buf, PSIZE_T size, SIZE_T max)
{
    UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(buf); UNREFERENCED_PARAMETER(max);
    *discard = FALSE; *size = 0;
    return E_NOTIMPL;
}
static HRESULT WINAPI EngineSetPolicy(PWINBIO_PIPELINE p, PWINBIO_ACCOUNT_POLICY arr, SIZE_T n) { UNREFERENCED_PARAMETER(p); UNREFERENCED_PARAMETER(arr); UNREFERENCED_PARAMETER(n); return S_OK; }

static WINBIO_ENGINE_INTERFACE EngineInterface = {
    WINBIO_ENGINE_INTERFACE_VERSION_3, WINBIO_ADAPTER_TYPE_ENGINE, sizeof(WINBIO_ENGINE_INTERFACE),
    { 0x2c4b8a71, 0x5f3e, 0x4b0a, { 0x8e, 0x21, 0x7d, 0x90, 0x1a, 0x6c, 0x3f, 0x52 } },
    EngineAttach, EngineDetach, EngineClearContext, EngineQueryFormat, EngineQueryIndexSize, EngineQueryHash, EngineSetHash,
    EngineSampleHint, EngineAcceptSample, EngineExport, EngineVerify, EngineIdentify, EngineCreateEnrollment,
    EngineUpdateEnrollment, EngineEnrollmentStatus, EngineEnrollmentHash, EngineCheckDuplicate, EngineCommitEnrollment,
    EngineDiscardEnrollment, EngineControl, EngineControl, EnginePower, EngineReserved1,
    EnginePipeline, EnginePipeline, EngineActivate, EngineActivate, EngineExtendedInfo, EngineIdentifyAll, EngineSetSelector,
    EngineSetEnrollParams, EngineExtEnrollStatus, EngineRefresh, EngineSelectCal, EngineQueryCal, EngineSetPolicy
};

HRESULT WINAPI WbioQueryEngineInterface(PWINBIO_ENGINE_INTERFACE *iface)
{
    *iface = &EngineInterface;
    return S_OK;
}

BOOL WINAPI DllMain(HINSTANCE h, DWORD reason, LPVOID r)
{
    UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(r);
    if (reason == DLL_PROCESS_ATTACH) FlowInit();
    return TRUE;
}
