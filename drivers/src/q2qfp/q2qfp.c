/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfp 0.1.0 (2026-12-07): WBDI device of the Galaxy Z Fold3 side fingerprint sensor (Goodix GW36T1) for the Windows
 * Biometric Framework. KMDF, root-enumerated (Root\Q2QFP), class Biometric, interface GUID_DEVINTERFACE_BIOMETRIC_READER.
 *
 * The sensor's SPI bus and its pads belong to TrustZone (fp1, 2026-12-07: the TLMM pages of gpio52-55 fault from the
 * normal world), and the Samsung trusted app securefp does every sensor transfer, image processing and matching. This
 * driver only does what the Samsung kernel driver does in secure mode (drivers/fingerprint/gw3x_common.c, GPL-2.0):
 *   - power: VDD_BTP_3P3 = main s2mpb02 LDO16 at 3.3 V (i2c-gpio gpio78 SDA / gpio79 SCL, 0x59, bit-banged as q2qspen),
 *     reset gpio39 (power on: 11 ms, reset high; hw reset: low 3 ms, high);
 *   - the interrupt line gpio38 (finger down / data ready, active high, pulled down), polled every 4 ms while a waiter
 *     is pending (no ACPI GpioInt: the device is root-enumerated).
 * The adapters in user mode (q2qfpadapter.dll, WinBioSvc) talk to the TA through QcTrEE and use this driver to wait for
 * the interrupt. IOCTLs: the WBDI set (GET_ATTRIBUTES, RESET, CALIBRATE, GET_SENSOR_STATUS, CAPTURE_DATA = wait for the
 * interrupt and return a 4-byte marker sample) and vendor IOCTLs (Q2QFP_IOCTL_*: power, hw reset, state, wait).
 * Device Parameters written back: Q2qFpState (power result, LDO16 value, last irq).
 */
#include <ntddk.h>
#include <wdf.h>
#include <initguid.h>
/* user-mode basics that winbio_types.h expects */
typedef ULONG DWORD;
typedef UCHAR BYTE;
typedef struct { LONG left, top, right, bottom; } RECT;
typedef struct { LONG x, y; } POINT;
typedef int BOOL;
#ifndef S_OK
#define S_OK ((HRESULT)0L)
#endif
#ifndef SECURITY_MAX_SID_SIZE
#define SECURITY_MAX_SID_SIZE 68
#endif
#include <winbio_ioctl.h>
#include "q2qfp_ioctl.h"

DEFINE_GUID(GUID_DEVINTERFACE_BIOMETRIC_READER_Q2Q, 0xe2b5183a, 0x99ea, 0x4cc3, 0xad, 0x6b, 0x80, 0xca, 0x8d, 0x71, 0x5b, 0x80);

#define TLMM_PAGE(pin)   (0x0F100000u + 0x1000u * (pin))
#define CFG_OE           0x200u
#define CFG_FUNC(c)      (((c) >> 2) & 0xFu)
#define IO_IN            1u
#define IO_OUT           2u
#define PULL_DOWN        1u
#define PMIC             0x59
#define REG_ID           0x1D
#define REG_L16          0x2D
#define LDO_EN           0x80
#define L16_3V3          0x6C
#define POLL_MS          4

enum { P_IRQ, P_RST, P_SDA, P_SCL, NPIN };
static const ULONG Pins[NPIN] = { 38, 39, 78, 79 };

typedef struct {
    volatile ULONG *Sda, *Scl;
    ULONG Released;
} Q2Q_BUS;

typedef struct {
    volatile ULONG *Pin[NPIN];
    BOOLEAN Mapped, Powered;
    ULONG PowerResult, L16Orig, L16Now, IrqCount, LastIrq;
    WDFQUEUE WaitQueue;
    WDFTIMER Timer;
    WDFSPINLOCK Lock;
    KEVENT BusLock;
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, Ctx)

DRIVER_INITIALIZE DriverEntry;
EVT_WDF_DRIVER_DEVICE_ADD EvtAdd;
EVT_WDF_DEVICE_PREPARE_HARDWARE EvtPrepare;
EVT_WDF_DEVICE_RELEASE_HARDWARE EvtRelease;
EVT_WDF_DEVICE_D0_ENTRY EvtD0Entry;
EVT_WDF_DEVICE_D0_EXIT EvtD0Exit;
EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL EvtIoctl;
EVT_WDF_TIMER EvtTimer;

/* ---- pads ---- */
static ULONG Cfg(PDEVICE_CONTEXT c, ULONG p) { return READ_REGISTER_ULONG((PULONG)c->Pin[p]); }
static VOID SetCfg(PDEVICE_CONTEXT c, ULONG p, ULONG v) { WRITE_REGISTER_ULONG((PULONG)c->Pin[p], v); }
static VOID Out(PDEVICE_CONTEXT c, ULONG p, BOOLEAN high) { WRITE_REGISTER_ULONG((PULONG)(c->Pin[p] + 1), high ? IO_OUT : 0); }
static BOOLEAN In(PDEVICE_CONTEXT c, ULONG p) { return (READ_REGISTER_ULONG((PULONG)(c->Pin[p] + 1)) & IO_IN) != 0; }

static VOID SleepMs(ULONG ms)
{
    LARGE_INTEGER t;
    t.QuadPart = -(LONGLONG)ms * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

/* ---- I2C bit-bang on the main s2mpb02 (external pull-ups; same code as q2qspen / q2qcovbb) ---- */
static VOID Line(const Q2Q_BUS *b, volatile ULONG *cfg, BOOLEAN high)
{
    if (high) {
        WRITE_REGISTER_ULONG((PULONG)cfg, b->Released);
    } else {
        WRITE_REGISTER_ULONG((PULONG)(cfg + 1), 0);
        WRITE_REGISTER_ULONG((PULONG)cfg, b->Released | CFG_OE);
    }
}
static BOOLEAN Get(volatile ULONG *cfg) { return (READ_REGISTER_ULONG((PULONG)(cfg + 1)) & IO_IN) != 0; }
static BOOLEAN SclHigh(const Q2Q_BUS *b)
{
    ULONG w;
    Line(b, b->Scl, TRUE);
    for (w = 0; w < 1000 && !Get(b->Scl); w++) KeStallExecutionProcessor(1);
    KeStallExecutionProcessor(5);
    return Get(b->Scl);
}
static VOID Start(const Q2Q_BUS *b) { Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5); SclHigh(b); Line(b, b->Sda, FALSE); KeStallExecutionProcessor(5); Line(b, b->Scl, FALSE); KeStallExecutionProcessor(5); }
static VOID Stop(const Q2Q_BUS *b) { Line(b, b->Sda, FALSE); KeStallExecutionProcessor(5); SclHigh(b); Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5); }
static BOOLEAN WriteByte(const Q2Q_BUS *b, UCHAR v)
{
    LONG bit;
    BOOLEAN ack;
    for (bit = 7; bit >= 0; bit--) { Line(b, b->Sda, ((v >> bit) & 1) != 0); KeStallExecutionProcessor(5); SclHigh(b); Line(b, b->Scl, FALSE); }
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5); SclHigh(b);
    ack = !Get(b->Sda);
    Line(b, b->Scl, FALSE); KeStallExecutionProcessor(5);
    return ack;
}
static UCHAR ReadByte(const Q2Q_BUS *b, BOOLEAN ack)
{
    LONG bit;
    UCHAR v = 0;
    Line(b, b->Sda, TRUE);
    for (bit = 7; bit >= 0; bit--) { KeStallExecutionProcessor(5); SclHigh(b); v = (UCHAR)((v << 1) | (Get(b->Sda) ? 1 : 0)); Line(b, b->Scl, FALSE); }
    Line(b, b->Sda, !ack); KeStallExecutionProcessor(5); SclHigh(b); Line(b, b->Scl, FALSE); Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5);
    return v;
}
static BOOLEAN BusIdle(const Q2Q_BUS *b)
{
    ULONG k;
    Line(b, b->Sda, TRUE); Line(b, b->Scl, TRUE); KeStallExecutionProcessor(20);
    for (k = 0; k < 9 && !Get(b->Sda); k++) { Line(b, b->Scl, FALSE); KeStallExecutionProcessor(5); SclHigh(b); }
    Stop(b);
    return Get(b->Sda) && Get(b->Scl);
}
static BOOLEAN ReadReg(const Q2Q_BUS *b, UCHAR reg, UCHAR *v)
{
    Start(b);
    if (!WriteByte(b, PMIC << 1) || !WriteByte(b, reg)) { Stop(b); return FALSE; }
    Start(b);
    if (!WriteByte(b, (PMIC << 1) | 1)) { Stop(b); return FALSE; }
    *v = ReadByte(b, FALSE);
    Stop(b);
    return TRUE;
}
static BOOLEAN WriteReg(const Q2Q_BUS *b, UCHAR reg, UCHAR v)
{
    BOOLEAN ok;
    UCHAR r = 0;
    Start(b);
    ok = WriteByte(b, PMIC << 1) && WriteByte(b, reg) && WriteByte(b, v);
    Stop(b);
    return ok && ReadReg(b, reg, &r) && r == v;
}

/* LDO16 on (TRUE) / off; returns 0 or an error step. Retried: q2qspen uses the same bus at its D0 entry/exit. */
static ULONG Rail(PDEVICE_CONTEXT c, BOOLEAN on)
{
    Q2Q_BUS b;
    UCHAR id = 0, l16 = 0;
    ULONG tries, result = 10;
    if (CFG_FUNC(Cfg(c, P_SDA)) != 0 || CFG_FUNC(Cfg(c, P_SCL)) != 0) return 2;
    b.Sda = c->Pin[P_SDA]; b.Scl = c->Pin[P_SCL]; b.Released = 0;
    KeWaitForSingleObject(&c->BusLock, Executive, KernelMode, FALSE, NULL);
    for (tries = 0; tries < 5 && result; tries++) {
        if (tries) SleepMs(20);
        if (!BusIdle(&b)) { result = 3; continue; }
        if (!ReadReg(&b, REG_ID, &id) || id != 0x90 || !ReadReg(&b, REG_L16, &l16)) { result = 4; continue; }
        if (!tries) c->L16Orig = l16;
        if (on) {
            if ((l16 & ~LDO_EN) != L16_3V3 && !WriteReg(&b, REG_L16, L16_3V3)) { result = 5; continue; }
            if (!WriteReg(&b, REG_L16, LDO_EN | L16_3V3)) { result = 6; continue; }
        } else if (l16 & LDO_EN) {
            if (!WriteReg(&b, REG_L16, (UCHAR)(l16 & ~LDO_EN))) { result = 7; continue; }
        }
        if (ReadReg(&b, REG_L16, &l16)) c->L16Now = l16;
        result = 0;
    }
    Line(&b, b.Sda, TRUE); Line(&b, b.Scl, TRUE);
    SetCfg(c, P_SDA, Cfg(c, P_SDA) & ~CFG_OE);
    SetCfg(c, P_SCL, Cfg(c, P_SCL) & ~CFG_OE);
    KeSetEvent(&c->BusLock, IO_NO_INCREMENT, FALSE);
    return result;
}

static VOID HwReset(PDEVICE_CONTEXT c)
{
    Out(c, P_RST, FALSE);
    SleepMs(3);
    Out(c, P_RST, TRUE);
    SleepMs(50);
}

static VOID SaveState(WDFDEVICE dev)
{
    PDEVICE_CONTEXT c = Ctx(dev);
    WDFKEY key;
    ULONG s[6];
    DECLARE_CONST_UNICODE_STRING(name, L"Q2qFpState");
    s[0] = c->PowerResult; s[1] = c->L16Orig; s[2] = c->L16Now; s[3] = c->Powered; s[4] = c->IrqCount; s[5] = c->LastIrq;
    if (NT_SUCCESS(WdfDeviceOpenRegistryKey(dev, PLUGPLAY_REGKEY_DEVICE, KEY_SET_VALUE, WDF_NO_OBJECT_ATTRIBUTES, &key))) {
        WdfRegistryAssignValue(key, &name, REG_BINARY, sizeof(s), s);
        WdfRegistryClose(key);
    }
}

static NTSTATUS FpPowerOn(WDFDEVICE dev)
{
    PDEVICE_CONTEXT c = Ctx(dev);
    if (!c->Mapped) return STATUS_DEVICE_NOT_READY;
    if (CFG_FUNC(Cfg(c, P_RST)) != 0 || CFG_FUNC(Cfg(c, P_IRQ)) != 0) { c->PowerResult = 1; SaveState(dev); return STATUS_DEVICE_CONFIGURATION_ERROR; }
    Out(c, P_RST, FALSE);
    SetCfg(c, P_RST, CFG_OE);
    SetCfg(c, P_IRQ, (2u << 6) | PULL_DOWN);
    c->PowerResult = Rail(c, TRUE);
    if (c->PowerResult) { SaveState(dev); return STATUS_DEVICE_POWER_FAILURE; }
    SleepMs(11);
    Out(c, P_RST, TRUE);
    SleepMs(5);
    HwReset(c);
    c->Powered = TRUE;
    SaveState(dev);
    return STATUS_SUCCESS;
}

static VOID FpPowerOff(WDFDEVICE dev)
{
    PDEVICE_CONTEXT c = Ctx(dev);
    if (!c->Mapped) return;
    Out(c, P_RST, FALSE);
    SleepMs(11);
    c->PowerResult = Rail(c, FALSE) ? 0x100 | c->PowerResult : c->PowerResult;
    c->Powered = FALSE;
    SaveState(dev);
}

/* ---- WBDI payloads ---- */
static VOID CompleteBlank(WDFREQUEST req, size_t outLen)
{
    PWINBIO_BLANK_PAYLOAD p;
    if (outLen < sizeof(*p) || !NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, sizeof(*p), (PVOID *)&p, NULL))) {
        WdfRequestComplete(req, STATUS_BUFFER_TOO_SMALL);
        return;
    }
    p->PayloadSize = sizeof(*p);
    p->WinBioHresult = S_OK;
    WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, sizeof(*p));
}

/* WBDI rule: when the buffer is too small for the payload, return its size in the first DWORD */
static BOOLEAN SizeOnly(WDFREQUEST req, size_t outLen, DWORD need)
{
    DWORD *p;
    if (outLen >= need) return FALSE;
    if (outLen >= sizeof(DWORD) && NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, sizeof(DWORD), (PVOID *)&p, NULL))) {
        *p = need;
        WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, sizeof(DWORD));
    } else {
        WdfRequestComplete(req, STATUS_BUFFER_TOO_SMALL);
    }
    return TRUE;
}

static VOID CopyWide(WINBIO_STRING dst, const WCHAR *src)
{
    ULONG i;
    for (i = 0; i + 1 < WINBIO_MAX_STRING_LEN && src[i]; i++) dst[i] = src[i];
    dst[i] = 0;
}

static VOID GetAttributes(WDFREQUEST req, size_t outLen)
{
    PWINBIO_SENSOR_ATTRIBUTES a;
    if (SizeOnly(req, outLen, sizeof(*a))) return;
    if (!NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, sizeof(*a), (PVOID *)&a, NULL))) { WdfRequestComplete(req, STATUS_INVALID_PARAMETER); return; }
    RtlZeroMemory(a, sizeof(*a));
    a->PayloadSize = sizeof(*a);
    a->WinBioHresult = S_OK;
    a->WinBioVersion.MajorVersion = WINBIO_WBDI_MAJOR_VERSION;
    a->WinBioVersion.MinorVersion = WINBIO_WBDI_MINOR_VERSION;
    a->SensorType = WINBIO_TYPE_FINGERPRINT;
    a->SensorSubType = WINBIO_FP_SENSOR_SUBTYPE_TOUCH;
    a->Capabilities = WINBIO_CAPABILITY_SENSOR;
    CopyWide(a->ManufacturerName, L"Goodix");
    CopyWide(a->ModelName, L"GW36T1 (Galaxy Z Fold3 side key)");
    CopyWide(a->SerialNumber, L"0");
    a->FirmwareVersion.MajorVersion = 0;
    a->FirmwareVersion.MinorVersion = 1;
    a->SupportedFormatEntries = 1;
    a->SupportedFormat[0].Owner = Q2QFP_FORMAT_OWNER;
    a->SupportedFormat[0].Type = Q2QFP_FORMAT_TYPE;
    WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, sizeof(*a));
}

static VOID GetStatus(WDFDEVICE dev, WDFREQUEST req, size_t outLen)
{
    PWINBIO_DIAGNOSTICS d;
    if (SizeOnly(req, outLen, sizeof(*d))) return;
    if (!NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, sizeof(*d), (PVOID *)&d, NULL))) { WdfRequestComplete(req, STATUS_INVALID_PARAMETER); return; }
    RtlZeroMemory(d, sizeof(*d));
    d->PayloadSize = sizeof(*d);
    d->WinBioHresult = S_OK;
    d->SensorStatus = Ctx(dev)->Powered ? WINBIO_SENSOR_READY : WINBIO_SENSOR_NOT_CALIBRATED;
    WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, sizeof(*d));
}

static VOID Calibrate(WDFREQUEST req, size_t outLen)
{
    PWINBIO_CALIBRATION_INFO p;
    if (SizeOnly(req, outLen, sizeof(*p))) return;
    if (!NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, sizeof(*p), (PVOID *)&p, NULL))) { WdfRequestComplete(req, STATUS_INVALID_PARAMETER); return; }
    RtlZeroMemory(p, sizeof(*p));
    p->PayloadSize = sizeof(*p);
    p->WinBioHresult = S_OK;
    WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, sizeof(*p));
}

/* a waiter (CAPTURE_DATA or Q2QFP_IOCTL_WAIT_IRQ) completes when gpio38 reads high */
static VOID CompleteWaiter(WDFREQUEST req, ULONG irq)
{
    WDF_REQUEST_PARAMETERS prm;
    WDF_REQUEST_PARAMETERS_INIT(&prm);
    WdfRequestGetParameters(req, &prm);
    if (prm.Parameters.DeviceIoControl.IoControlCode == IOCTL_BIOMETRIC_CAPTURE_DATA) {
        PWINBIO_CAPTURE_DATA d;
        DWORD size = (DWORD)(FIELD_OFFSET(WINBIO_CAPTURE_DATA, CaptureData.Data) + 4);
        if (NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, size, (PVOID *)&d, NULL))) {
            d->PayloadSize = size;
            d->WinBioHresult = S_OK;
            d->SensorStatus = WINBIO_SENSOR_ACCEPT;
            d->RejectDetail = 0;
            d->CaptureData.Size = 4;
            RtlCopyMemory(d->CaptureData.Data, "Q2QF", 4);
            WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, size);
        } else {
            WdfRequestComplete(req, STATUS_BUFFER_TOO_SMALL);
        }
    } else {
        ULONG *o;
        if (NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, sizeof(ULONG), (PVOID *)&o, NULL))) {
            *o = irq;
            WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, sizeof(ULONG));
        } else {
            WdfRequestComplete(req, STATUS_SUCCESS);
        }
    }
}

VOID EvtTimer(WDFTIMER timer)
{
    WDFDEVICE dev = (WDFDEVICE)WdfTimerGetParentObject(timer);
    PDEVICE_CONTEXT c = Ctx(dev);
    WDFREQUEST req;
    BOOLEAN high = c->Mapped && In(c, P_IRQ);
    if (high) {
        c->IrqCount++;
        c->LastIrq = (ULONG)(KeQueryInterruptTime() / 10000);
        while (NT_SUCCESS(WdfIoQueueRetrieveNextRequest(c->WaitQueue, &req))) CompleteWaiter(req, 1);
        return;
    }
    {
        WDF_IO_QUEUE_STATE st = WdfIoQueueGetState(c->WaitQueue, NULL, NULL);
        if (!WDF_IO_QUEUE_IDLE(st)) WdfTimerStart(c->Timer, WDF_REL_TIMEOUT_IN_MS(POLL_MS));
    }
}

VOID EvtIoctl(WDFQUEUE queue, WDFREQUEST req, size_t outLen, size_t inLen, ULONG code)
{
    WDFDEVICE dev = WdfIoQueueGetDevice(queue);
    PDEVICE_CONTEXT c = Ctx(dev);
    NTSTATUS st;
    switch (code) {
    case IOCTL_BIOMETRIC_GET_ATTRIBUTES: GetAttributes(req, outLen); return;
    case IOCTL_BIOMETRIC_RESET: CompleteBlank(req, outLen); return;
    case IOCTL_BIOMETRIC_CALIBRATE: Calibrate(req, outLen); return;
    case IOCTL_BIOMETRIC_GET_SENSOR_STATUS: GetStatus(dev, req, outLen); return;
    case IOCTL_BIOMETRIC_CAPTURE_DATA:
        if (inLen < sizeof(WINBIO_CAPTURE_PARAMETERS)) { WdfRequestComplete(req, STATUS_INVALID_PARAMETER); return; }
        if (SizeOnly(req, outLen, (DWORD)(FIELD_OFFSET(WINBIO_CAPTURE_DATA, CaptureData.Data) + 4))) return;
        /* fall through: wait for the interrupt */
    case Q2QFP_IOCTL_WAIT_IRQ:
        if (c->Mapped && In(c, P_IRQ)) { CompleteWaiter(req, 1); return; }
        st = WdfRequestForwardToIoQueue(req, c->WaitQueue);
        if (!NT_SUCCESS(st)) { WdfRequestComplete(req, st); return; }
        WdfTimerStart(c->Timer, WDF_REL_TIMEOUT_IN_MS(POLL_MS));
        return;
    case Q2QFP_IOCTL_POWER: {
        ULONG *in;
        if (!NT_SUCCESS(WdfRequestRetrieveInputBuffer(req, sizeof(ULONG), (PVOID *)&in, NULL))) { WdfRequestComplete(req, STATUS_INVALID_PARAMETER); return; }
        if (*in) st = FpPowerOn(dev); else { FpPowerOff(dev); st = STATUS_SUCCESS; }
        WdfRequestComplete(req, st);
        return;
    }
    case Q2QFP_IOCTL_HW_RESET:
        if (!c->Powered) { WdfRequestComplete(req, STATUS_DEVICE_NOT_READY); return; }
        HwReset(c);
        WdfRequestComplete(req, STATUS_SUCCESS);
        return;
    case Q2QFP_IOCTL_STATE: {
        Q2QFP_STATE *s;
        if (!NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, sizeof(*s), (PVOID *)&s, NULL))) { WdfRequestComplete(req, STATUS_BUFFER_TOO_SMALL); return; }
        s->Version = Q2QFP_VERSION;
        s->Powered = c->Powered;
        s->PowerResult = c->PowerResult;
        s->L16 = c->L16Now;
        s->Irq = c->Mapped ? In(c, P_IRQ) : 0xFF;
        s->IrqCount = c->IrqCount;
        s->ResetPad = c->Mapped ? Cfg(c, P_RST) : 0;
        s->IrqPad = c->Mapped ? Cfg(c, P_IRQ) : 0;
        WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, sizeof(*s));
        return;
    }
    default:
        WdfRequestComplete(req, STATUS_INVALID_DEVICE_REQUEST);
    }
}

NTSTATUS EvtPrepare(WDFDEVICE dev, WDFCMRESLIST raw, WDFCMRESLIST xlat)
{
    PDEVICE_CONTEXT c = Ctx(dev);
    ULONG i;
    UNREFERENCED_PARAMETER(raw);
    UNREFERENCED_PARAMETER(xlat);
    for (i = 0; i < NPIN; i++) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = TLMM_PAGE(Pins[i]);
        c->Pin[i] = (volatile ULONG *)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
        if (!c->Pin[i]) return STATUS_INSUFFICIENT_RESOURCES;
    }
    c->Mapped = TRUE;
    return STATUS_SUCCESS;
}

NTSTATUS EvtRelease(WDFDEVICE dev, WDFCMRESLIST xlat)
{
    PDEVICE_CONTEXT c = Ctx(dev);
    ULONG i;
    UNREFERENCED_PARAMETER(xlat);
    c->Mapped = FALSE;
    for (i = 0; i < NPIN; i++) {
        if (c->Pin[i]) MmUnmapIoSpace((PVOID)c->Pin[i], 8);
        c->Pin[i] = NULL;
    }
    return STATUS_SUCCESS;
}

NTSTATUS EvtD0Entry(WDFDEVICE dev, WDF_POWER_DEVICE_STATE prev)
{
    UNREFERENCED_PARAMETER(prev);
    (VOID)FpPowerOn(dev);     /* a rail failure leaves the device started; GET_SENSOR_STATUS reports it */
    return STATUS_SUCCESS;
}

NTSTATUS EvtD0Exit(WDFDEVICE dev, WDF_POWER_DEVICE_STATE target)
{
    UNREFERENCED_PARAMETER(target);
    WdfTimerStop(Ctx(dev)->Timer, FALSE);
    FpPowerOff(dev);
    return STATUS_SUCCESS;
}

NTSTATUS EvtAdd(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_IO_QUEUE_CONFIG qc;
    WDF_TIMER_CONFIG tc;
    WDFDEVICE dev;
    PDEVICE_CONTEXT c;
    NTSTATUS st;
    UNREFERENCED_PARAMETER(driver);

    WdfDeviceInitSetDeviceType(init, FILE_DEVICE_BIOMETRIC);
    WdfDeviceInitSetExclusive(init, FALSE);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = EvtPrepare;
    pnp.EvtDeviceReleaseHardware = EvtRelease;
    pnp.EvtDeviceD0Entry = EvtD0Entry;
    pnp.EvtDeviceD0Exit = EvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &pnp);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, DEVICE_CONTEXT);
    st = WdfDeviceCreate(&init, &attr, &dev);
    if (!NT_SUCCESS(st)) return st;
    c = Ctx(dev);
    KeInitializeEvent(&c->BusLock, SynchronizationEvent, TRUE);

    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qc, WdfIoQueueDispatchParallel);
    qc.EvtIoDeviceControl = EvtIoctl;
    st = WdfIoQueueCreate(dev, &qc, WDF_NO_OBJECT_ATTRIBUTES, NULL);
    if (!NT_SUCCESS(st)) return st;
    WDF_IO_QUEUE_CONFIG_INIT(&qc, WdfIoQueueDispatchManual);
    st = WdfIoQueueCreate(dev, &qc, WDF_NO_OBJECT_ATTRIBUTES, &c->WaitQueue);
    if (!NT_SUCCESS(st)) return st;

    WDF_TIMER_CONFIG_INIT(&tc, EvtTimer);
    WDF_OBJECT_ATTRIBUTES_INIT(&attr);
    attr.ParentObject = dev;
    attr.ExecutionLevel = WdfExecutionLevelPassive;
    st = WdfTimerCreate(&tc, &attr, &c->Timer);
    if (!NT_SUCCESS(st)) return st;
    return WdfDeviceCreateDeviceInterface(dev, &GUID_DEVINTERFACE_BIOMETRIC_READER_Q2Q, NULL);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT object, PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, EvtAdd);
    return WdfDriverCreate(object, path, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
