/* SPDX-License-Identifier: GPL-2.0-only
 * q2qese (2026-12-09, fingerprint front): raw I2C access to the Samsung K250A embedded secure element of the
 * SM-F926B (q2q device tree: i2c@a80000 = QUP_1_SE_0, client k250a@23, compatible "sec_k250a"). Own code (KMDF 1.15).
 *
 * The device is ACPI\Q2QE0250 (SSDT Q2QESE) with ONE I2cSerialBusV2 connection (0x23 on \_SB.IC09). The driver only moves
 * bytes: the ISO 7816-3 T=1 framing (NAD 0x12/0x21, LRC) and the APDUs live in the user-mode client (q2q_fptest 'ese').
 * Interface: device interface GUID_Q2QESE, opened by Administrators/SYSTEM only (INF security descriptor). METHOD_BUFFERED:
 *   IOCTL_Q2QESE_WRITE  in  = bytes to write (1..Q2QESE_MAX)          -> one SPB write transfer
 *   IOCTL_Q2QESE_READ   in  = ULONG count (1..Q2QESE_MAX), out = count -> one SPB read transfer
 * No retry, no polling and no protocol logic in the kernel; every SPB status is returned to the caller.
 * No power control: the 1.8 V supply (pm8350c LDO3) is not touched by this driver.
 * 0.2.0 (2026-12-13): S0 idle. The device idles to D3 2 s after the last handle is closed (no wake); an open handle keeps it
 * in D0 (WdfDeviceStopIdle), so a T=1 session is never power-cycled; after a D3 -> D0 entry it waits 50 ms before any I2C
 * transfer. With the daily UEFI (Q2qL3cVoteDxe votes L3C) the rail stays on in D3; a PEP entry that drops L3C in D3 was
 * tried and left the rail on, so it is not used.
 */
#include <ntddk.h>
#include <wdf.h>
#include <spb.h>
#define RESHUB_USE_HELPER_ROUTINES
#include <reshub.h>
#include <ntstrsafe.h>
#include <initguid.h>

DEFINE_GUID(GUID_Q2QESE, 0x6f2a9c41, 0x3b7d, 0x4e58, 0x9a, 0x12, 0x5c, 0x8e, 0x0d, 0x4b, 0x71, 0xa3);
#define IOCTL_Q2QESE_WRITE CTL_CODE(0x8e5e, 0x801, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define IOCTL_Q2QESE_READ  CTL_CODE(0x8e5e, 0x802, METHOD_BUFFERED, FILE_ANY_ACCESS)
#define Q2QESE_MAX 272

typedef struct {
    WDFIOTARGET Target;
    LARGE_INTEGER ConnId;
    BOOLEAN HaveConn;
} Q2Q_ESE_CTX, *PQ2Q_ESE_CTX;
typedef struct { BOOLEAN Held; } Q2Q_ESE_FILE, *PQ2Q_ESE_FILE;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(Q2Q_ESE_FILE, Q2qEseFile)
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(Q2Q_ESE_CTX, Q2qEseCtx)

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD Q2qEseAdd;
static EVT_WDF_DEVICE_PREPARE_HARDWARE Q2qEsePrepare;
static EVT_WDF_DEVICE_RELEASE_HARDWARE Q2qEseRelease;
static EVT_WDF_IO_QUEUE_IO_DEVICE_CONTROL Q2qEseIoctl;
static EVT_WDF_DEVICE_D0_ENTRY Q2qEseD0Entry;
static EVT_WDF_DEVICE_FILE_CREATE Q2qEseCreate;
static EVT_WDF_FILE_CLOSE Q2qEseClose;

/* 0.2.0: the K250A was unpowered in D3 (PEP vote off): give it time to boot */
static NTSTATUS Q2qEseD0Entry(WDFDEVICE Device, WDF_POWER_DEVICE_STATE Previous)
{
    LARGE_INTEGER d;
    UNREFERENCED_PARAMETER(Device);
    if (Previous != WdfPowerDeviceD0) {
        d.QuadPart = -50 * 10000LL;
        KeDelayExecutionThread(KernelMode, FALSE, &d);
    }
    return STATUS_SUCCESS;
}

/* 0.2.0: D0 for as long as a handle is open */
static VOID Q2qEseCreate(WDFDEVICE Device, WDFREQUEST Request, WDFFILEOBJECT File)
{
    PQ2Q_ESE_FILE f = Q2qEseFile(File);
    NTSTATUS st = WdfDeviceStopIdle(Device, TRUE);
    f->Held = NT_SUCCESS(st);
    WdfRequestComplete(Request, st);
}

static VOID Q2qEseClose(WDFFILEOBJECT File)
{
    PQ2Q_ESE_FILE f = Q2qEseFile(File);
    if (f->Held) { f->Held = FALSE; WdfDeviceResumeIdle(WdfFileObjectGetDevice(File)); }
}

static NTSTATUS Q2qEsePrepare(WDFDEVICE Device, WDFCMRESLIST Raw, WDFCMRESLIST Translated)
{
    PQ2Q_ESE_CTX c = Q2qEseCtx(Device);
    ULONG i, count = WdfCmResourceListGetCount(Translated);
    WDF_IO_TARGET_OPEN_PARAMS open;
    NTSTATUS st;
    DECLARE_UNICODE_STRING_SIZE(path, RESOURCE_HUB_PATH_SIZE);
    UNREFERENCED_PARAMETER(Raw);
    c->HaveConn = FALSE;
    for (i = 0; i < count; i++) {
        PCM_PARTIAL_RESOURCE_DESCRIPTOR d = WdfCmResourceListGetDescriptor(Translated, i);
        if (d && d->Type == CmResourceTypeConnection && d->u.Connection.Class == CM_RESOURCE_CONNECTION_CLASS_SERIAL &&
            d->u.Connection.Type == CM_RESOURCE_CONNECTION_TYPE_SERIAL_I2C) {
            if (c->HaveConn) return STATUS_INVALID_DEVICE_STATE;   /* exactly one I2C connection is expected */
            c->ConnId.LowPart = d->u.Connection.IdLowPart;
            c->ConnId.HighPart = d->u.Connection.IdHighPart;
            c->HaveConn = TRUE;
        }
    }
    if (!c->HaveConn) return STATUS_INSUFFICIENT_RESOURCES;
    st = RESOURCE_HUB_CREATE_PATH_FROM_ID(&path, c->ConnId.LowPart, c->ConnId.HighPart);
    if (!NT_SUCCESS(st)) return st;
    st = WdfIoTargetCreate(Device, WDF_NO_OBJECT_ATTRIBUTES, &c->Target);
    if (!NT_SUCCESS(st)) return st;
    WDF_IO_TARGET_OPEN_PARAMS_INIT_OPEN_BY_NAME(&open, &path, GENERIC_READ | GENERIC_WRITE);
    st = WdfIoTargetOpen(c->Target, &open);
    if (!NT_SUCCESS(st)) {
        WdfObjectDelete(c->Target);
        c->Target = NULL;
    }
    return st;
}

static NTSTATUS Q2qEseRelease(WDFDEVICE Device, WDFCMRESLIST Translated)
{
    PQ2Q_ESE_CTX c = Q2qEseCtx(Device);
    UNREFERENCED_PARAMETER(Translated);
    if (c->Target) { WdfIoTargetClose(c->Target); WdfObjectDelete(c->Target); c->Target = NULL; }
    return STATUS_SUCCESS;
}

static VOID Q2qEseIoctl(WDFQUEUE Queue, WDFREQUEST Request, size_t OutLen, size_t InLen, ULONG Code)
{
    PQ2Q_ESE_CTX c = Q2qEseCtx(WdfIoQueueGetDevice(Queue));
    NTSTATUS st = STATUS_INVALID_DEVICE_REQUEST;
    ULONG_PTR done = 0, moved = 0;
    PVOID in = NULL, out = NULL;
    WDF_MEMORY_DESCRIPTOR md;
    WDF_REQUEST_SEND_OPTIONS opt;
    WDF_REQUEST_SEND_OPTIONS_INIT(&opt, WDF_REQUEST_SEND_OPTION_TIMEOUT);
    opt.Timeout = WDF_REL_TIMEOUT_IN_MS(500);
    if (!c->Target) { WdfRequestComplete(Request, STATUS_DEVICE_NOT_READY); return; }
    switch (Code) {
    case IOCTL_Q2QESE_WRITE:
        if (InLen == 0 || InLen > Q2QESE_MAX) { st = STATUS_INVALID_PARAMETER; break; }
        st = WdfRequestRetrieveInputBuffer(Request, InLen, &in, NULL);
        if (!NT_SUCCESS(st)) break;
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&md, in, (ULONG)InLen);
        st = WdfIoTargetSendWriteSynchronously(c->Target, NULL, &md, NULL, &opt, &moved);
        done = 0;
        if (NT_SUCCESS(st) && moved != InLen) st = STATUS_IO_DEVICE_ERROR;
        break;
    case IOCTL_Q2QESE_READ: {
        ULONG n;
        if (InLen != sizeof(ULONG)) { st = STATUS_INVALID_PARAMETER; break; }
        st = WdfRequestRetrieveInputBuffer(Request, sizeof(ULONG), &in, NULL);
        if (!NT_SUCCESS(st)) break;
        n = *(ULONG *)in;
        if (n == 0 || n > Q2QESE_MAX || OutLen < n) { st = STATUS_INVALID_PARAMETER; break; }
        st = WdfRequestRetrieveOutputBuffer(Request, n, &out, NULL);
        if (!NT_SUCCESS(st)) break;
        WDF_MEMORY_DESCRIPTOR_INIT_BUFFER(&md, out, n);
        st = WdfIoTargetSendReadSynchronously(c->Target, NULL, &md, NULL, &opt, &moved);
        if (NT_SUCCESS(st)) done = moved;
        break;
    }
    default:
        break;
    }
    WdfRequestCompleteWithInformation(Request, st, done);
}

static NTSTATUS Q2qEseAdd(WDFDRIVER Driver, PWDFDEVICE_INIT Init)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_IO_QUEUE_CONFIG q;
    WDFDEVICE dev;
    NTSTATUS st;
    UNREFERENCED_PARAMETER(Driver);
    WDF_FILEOBJECT_CONFIG fo;
    WDF_OBJECT_ATTRIBUTES fattr;
    WDF_DEVICE_POWER_POLICY_IDLE_SETTINGS idle;
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDevicePrepareHardware = Q2qEsePrepare;
    pnp.EvtDeviceReleaseHardware = Q2qEseRelease;
    pnp.EvtDeviceD0Entry = Q2qEseD0Entry;
    WdfDeviceInitSetPnpPowerEventCallbacks(Init, &pnp);
    WDF_FILEOBJECT_CONFIG_INIT(&fo, Q2qEseCreate, Q2qEseClose, WDF_NO_EVENT_CALLBACK);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&fattr, Q2Q_ESE_FILE);
    fattr.ExecutionLevel = WdfExecutionLevelPassive;
    WdfDeviceInitSetFileObjectConfig(Init, &fo, &fattr);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, Q2Q_ESE_CTX);
    attr.ExecutionLevel = WdfExecutionLevelPassive;   /* 0.1.1: the synchronous SPB sends need PASSIVE_LEVEL; never called above it */
    st = WdfDeviceCreate(&Init, &attr, &dev);
    if (!NT_SUCCESS(st)) return st;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&q, WdfIoQueueDispatchSequential);
    q.EvtIoDeviceControl = Q2qEseIoctl;
    st = WdfIoQueueCreate(dev, &q, WDF_NO_OBJECT_ATTRIBUTES, NULL);
    if (!NT_SUCCESS(st)) return st;
    WDF_DEVICE_POWER_POLICY_IDLE_SETTINGS_INIT(&idle, IdleCannotWakeFromS0);   /* 0.2.0: D3 (PEP: L3C off) when unused */
    idle.IdleTimeout = 2000;
    idle.UserControlOfIdleSettings = IdleDoNotAllowUserControl;
    st = WdfDeviceAssignS0IdleSettings(dev, &idle);
    if (!NT_SUCCESS(st)) return st;
    return WdfDeviceCreateDeviceInterface(dev, &GUID_Q2QESE, NULL);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT DriverObject, PUNICODE_STRING RegistryPath)
{
    WDF_DRIVER_CONFIG cfg;
    WDF_DRIVER_CONFIG_INIT(&cfg, Q2qEseAdd);
    return WdfDriverCreate(DriverObject, RegistryPath, WDF_NO_OBJECT_ATTRIBUTES, &cfg, WDF_NO_HANDLE);
}
