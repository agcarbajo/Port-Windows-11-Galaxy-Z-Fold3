/* SPDX-License-Identifier: GPL-2.0-only
 * q2qspen 0.1.0 (2026-12-06; rail: main s2mpb02 (i2c-gpio i2c@51: gpio78 SDA / gpio79 SCL, 0x59) LDO11 = wacom_avdd 3.3 V at D0 entry/exit): S Pen (Wacom W90xx at 0x56, digitizer of the inner panel) as a Windows HID pen.
 * KMDF lower filter under MsHidKmdf (vhidmini model), root-enumerated (Root\Q2QSPEN): no ACPI node is needed.
 * Transport: the digitizer's pads gpio44 SDA / gpio45 SCL driven as open-drain GPIOs with the pad pull-up (the GENI SE of
 * i2c@a88000 is not used, as for the cover touch: q2qcovbb / q2q_stm_fold); IRQ = gpio50 (input, no bias, active low)
 * polled by a worker thread every 4 ms; while the pen is in range the timer resolution is raised to 1 ms.
 * Protocol (Samsung kernel drivers/input/wacom/wacom_i2c.c, GPL-2.0): query = plain 32-byte read at D0 entry, then
 * COM_SAMPLERATE_START (0x31); every asserted IRQ = one 17-byte packet read; COM_SAMPLERATE_STOP (0x30) at D0 exit.
 * FWE (gpio47) is only read, never driven; no firmware path exists in this driver.
 * Device Parameters: InvertX/InvertY/Swap (default 1 1 0 since 2026-12-07: the pen test showed 1 0 1, the DT "wacom,invert",
 * rotated 90 degrees; X is the long raw axis, as in the HID descriptor), written back: Q2qSpenQuery (32 bytes),
 * Q2qSpenState (open step / last status), Q2qSpenPackets (coordinate packets, refreshed every ~2 s when it changed).
 */
#include <ntddk.h>
#include <wdf.h>
#include <hidport.h>
#include "q2qspen_protocol.h"

#define TLMM_PAGE(pin)  (0x0F100000u + 0x1000u * (pin))
#define CFG_OE          0x200u
#define IO_IN           1u
#define HALF_US         2
#define WACOM           0x56
#define NPIN            6
#define SUB_PMIC        0x59
#define REG_ID          0x1D
#define REG_L11         0x28
#define LDO_EN          0x80
#define L11_3V3         0x6C
#define POLL_MS         4

enum { P_SDA, P_SCL, P_FWE, P_IRQ, P_B_SDA, P_B_SCL };
static const ULONG Pins[NPIN] = { 44, 45, 47, 50, 78, 79 };

typedef struct { volatile ULONG *Sda, *Scl; ULONG Released; } Q2Q_BUS;

typedef struct {
    WDFQUEUE ReadQueue;
    volatile ULONG *Pin[NPIN];
    ULONG SavedCfg[NPIN];
    BOOLEAN Mapped, Running, HiRes, RailSet;
    UCHAR L11Orig;
    Q2Q_BUS Bus, BusB;
    PKTHREAD Thread;
    KEVENT StopEvent;
    Q2QSPEN_QUERY Query;
    BOOLEAN QueryOk;
    Q2QSPEN_STATE State;
    ULONG InvertX, InvertY, Swap;
    ULONG Packets, PacketsSaved, BusErrors, State0;
    UCHAR QueryRaw[Q2QSPEN_QUERY_SIZE];
} DEVICE_CONTEXT, *PDEVICE_CONTEXT;
WDF_DECLARE_CONTEXT_TYPE_WITH_NAME(DEVICE_CONTEXT, GetCtx)

DRIVER_INITIALIZE DriverEntry;
static EVT_WDF_DRIVER_DEVICE_ADD EvtDeviceAdd;
static EVT_WDF_DEVICE_D0_ENTRY EvtD0Entry;
static EVT_WDF_DEVICE_D0_EXIT EvtD0Exit;
static EVT_WDF_IO_QUEUE_IO_INTERNAL_DEVICE_CONTROL EvtInternalIoctl;

/* ---------------- open-drain bit-bang (same scheme as q2qcovbb / q2q_stm_gpio.c) ---------------- */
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
static VOID SclHigh(const Q2Q_BUS *b)
{
    ULONG w;
    Line(b, b->Scl, TRUE);
    for (w = 0; w < 1000 && !Get(b->Scl); w++) KeStallExecutionProcessor(1);
    KeStallExecutionProcessor(HALF_US);
}
static VOID Start(const Q2Q_BUS *b)
{
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    Line(b, b->Sda, FALSE); KeStallExecutionProcessor(HALF_US);
    Line(b, b->Scl, FALSE); KeStallExecutionProcessor(HALF_US);
}
static VOID Stop(const Q2Q_BUS *b)
{
    Line(b, b->Sda, FALSE); KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(HALF_US);
}
static BOOLEAN WriteByte(const Q2Q_BUS *b, UCHAR v)
{
    LONG bit;
    BOOLEAN ack;
    for (bit = 7; bit >= 0; bit--) {
        Line(b, b->Sda, ((v >> bit) & 1) != 0);
        KeStallExecutionProcessor(HALF_US);
        SclHigh(b);
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    ack = !Get(b->Sda);
    Line(b, b->Scl, FALSE); KeStallExecutionProcessor(HALF_US);
    return ack;
}
static UCHAR ReadByte(const Q2Q_BUS *b, BOOLEAN ack)
{
    LONG bit;
    UCHAR v = 0;
    Line(b, b->Sda, TRUE);
    for (bit = 7; bit >= 0; bit--) {
        KeStallExecutionProcessor(HALF_US);
        SclHigh(b);
        v = (UCHAR)((v << 1) | (Get(b->Sda) ? 1 : 0));
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, !ack); KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    Line(b, b->Scl, FALSE);
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(HALF_US);
    return v;
}
static BOOLEAN BusIdle(const Q2Q_BUS *b)
{
    ULONG k;
    Line(b, b->Sda, TRUE); Line(b, b->Scl, TRUE);
    KeStallExecutionProcessor(HALF_US * 4);
    for (k = 0; k < 9 && !Get(b->Sda); k++) { Line(b, b->Scl, FALSE); KeStallExecutionProcessor(HALF_US); SclHigh(b); }
    Stop(b);
    return Get(b->Sda) && Get(b->Scl);
}
static BOOLEAN Recv(const Q2Q_BUS *b, UCHAR addr, UCHAR *d, ULONG n)
{
    ULONG i;
    Start(b);
    if (!WriteByte(b, (UCHAR)((addr << 1) | 1))) { Stop(b); return FALSE; }
    for (i = 0; i < n; i++) d[i] = ReadByte(b, i + 1 < n);
    Stop(b);
    return TRUE;
}
static BOOLEAN Send(const Q2Q_BUS *b, UCHAR addr, const UCHAR *d, ULONG n)
{
    ULONG i;
    BOOLEAN ok;
    Start(b);
    ok = WriteByte(b, (UCHAR)(addr << 1));
    for (i = 0; ok && i < n; i++) ok = WriteByte(b, d[i]);
    Stop(b);
    return ok;
}
static BOOLEAN ReadReg(const Q2Q_BUS *b, UCHAR addr, UCHAR reg, UCHAR *v)
{
    Start(b);
    if (!WriteByte(b, (UCHAR)(addr << 1)) || !WriteByte(b, reg)) { Stop(b); return FALSE; }
    Start(b);
    if (!WriteByte(b, (UCHAR)((addr << 1) | 1))) { Stop(b); return FALSE; }
    *v = ReadByte(b, FALSE);
    Stop(b);
    return TRUE;
}
static BOOLEAN WriteRegChecked(const Q2Q_BUS *b, UCHAR addr, UCHAR reg, UCHAR v)
{
    ULONG t;
    UCHAR r = 0, d[2];
    d[0] = reg; d[1] = v;
    for (t = 0; t < 3; t++) {          /* the cover touch driver also uses this bus at its open/close: verify and retry */
        if (!BusIdle(b)) continue;
        if (Send(b, addr, d, 2) && ReadReg(b, addr, reg, &r) && r == v) return TRUE;
    }
    return FALSE;
}

/* ---------------- registry ---------------- */
static VOID RegPut(WDFDEVICE dev, PCWSTR name, ULONG type, PVOID data, ULONG size)
{
    WDFKEY key;
    UNICODE_STRING n;
    if (!NT_SUCCESS(WdfDeviceOpenRegistryKey(dev, PLUGPLAY_REGKEY_DEVICE, KEY_SET_VALUE, WDF_NO_OBJECT_ATTRIBUTES, &key))) return;
    RtlInitUnicodeString(&n, name);
    if (type == REG_DWORD) WdfRegistryAssignULong(key, &n, *(PULONG)data);
    else WdfRegistryAssignValue(key, &n, type, size, data);
    WdfRegistryClose(key);
}
static ULONG RegGet(WDFDEVICE dev, PCWSTR name, ULONG def)
{
    WDFKEY key;
    UNICODE_STRING n;
    ULONG v = def;
    if (!NT_SUCCESS(WdfDeviceOpenRegistryKey(dev, PLUGPLAY_REGKEY_DEVICE, KEY_READ, WDF_NO_OBJECT_ATTRIBUTES, &key))) return def;
    RtlInitUnicodeString(&n, name);
    if (!NT_SUCCESS(WdfRegistryQueryULong(key, &n, &v))) v = def;
    WdfRegistryClose(key);
    return v;
}

/* ---------------- report delivery ---------------- */
static VOID Deliver(PDEVICE_CONTEXT c)
{
    WDFREQUEST req;
    PVOID buf;
    size_t len;
    UCHAR report[Q2QSPEN_REPORT_SIZE];
    Q2qSpenBuildReport(&c->State, report);
    if (!NT_SUCCESS(WdfIoQueueRetrieveNextRequest(c->ReadQueue, &req))) return;   /* nobody reading: drop */
    if (NT_SUCCESS(WdfRequestRetrieveOutputBuffer(req, Q2QSPEN_REPORT_SIZE, &buf, &len))) {
        RtlCopyMemory(buf, report, Q2QSPEN_REPORT_SIZE);
        WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, Q2QSPEN_REPORT_SIZE);
    } else {
        WdfRequestComplete(req, STATUS_BUFFER_TOO_SMALL);
    }
}

static VOID PollThread(PVOID context)
{
    WDFDEVICE dev = (WDFDEVICE)context;
    PDEVICE_CONTEXT c = GetCtx(dev);
    LARGE_INTEGER wait;
    UCHAR pkt[Q2QSPEN_EVENT_SIZE];
    ULONG ticks = 0, burst;
    wait.QuadPart = -(LONGLONG)POLL_MS * 10000;
    while (KeWaitForSingleObject(&c->StopEvent, Executive, KernelMode, FALSE, &wait) == STATUS_TIMEOUT) {
        for (burst = 0; c->QueryOk && burst < 4 && !Get(c->Pin[P_IRQ]); burst++) {   /* no query: no bus traffic at all */
            if (!Recv(&c->Bus, WACOM, pkt, Q2QSPEN_EVENT_SIZE)) { c->BusErrors++; BusIdle(&c->Bus); break; }
            if ((pkt[0] & 0x0F) == Q2QSPEN_COORD_PACKET) c->Packets++;
            if (c->QueryOk && Q2qSpenParseEvent(pkt, &c->Query, (int)c->InvertX, (int)c->InvertY, (int)c->Swap, &c->State)) Deliver(c);
        }
        if (c->State.InRange && !c->HiRes) { ExSetTimerResolution(10000, TRUE); c->HiRes = TRUE; }
        if (!c->State.InRange && c->HiRes) { ExSetTimerResolution(0, FALSE); c->HiRes = FALSE; }
        if (++ticks >= 500) {                       /* ~2 s */
            ticks = 0;
            if (c->Packets != c->PacketsSaved) { c->PacketsSaved = c->Packets; RegPut(dev, L"Q2qSpenPackets", REG_DWORD, &c->PacketsSaved, 4); }
        }
    }
    if (c->HiRes) { ExSetTimerResolution(0, FALSE); c->HiRes = FALSE; }
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID Unmap(PDEVICE_CONTEXT c)
{
    ULONG i;
    for (i = 0; i < NPIN; i++) {
        if (c->Pin[i]) {
            if (c->Mapped && (i == P_SDA || i == P_SCL)) WRITE_REGISTER_ULONG((PULONG)c->Pin[i], c->SavedCfg[i]);
            if (c->Mapped && (i == P_B_SDA || i == P_B_SCL)) WRITE_REGISTER_ULONG((PULONG)c->Pin[i], c->SavedCfg[i] & ~CFG_OE);
            MmUnmapIoSpace((PVOID)c->Pin[i], 8);
            c->Pin[i] = NULL;
        }
    }
    c->Mapped = FALSE;
}

static NTSTATUS EvtD0Entry(WDFDEVICE dev, WDF_POWER_DEVICE_STATE previous)
{
    PDEVICE_CONTEXT c = GetCtx(dev);
    ULONG i, tries, state[4] = {0};
    HANDLE h;
    NTSTATUS status;
    OBJECT_ATTRIBUTES oa;
    UNREFERENCED_PARAMETER(previous);

    c->InvertX = RegGet(dev, L"InvertX", 1);
    c->InvertY = RegGet(dev, L"InvertY", 1);
    c->Swap = RegGet(dev, L"Swap", 0);
    for (i = 0; i < NPIN; i++) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = TLMM_PAGE(Pins[i]);
        c->Pin[i] = (volatile ULONG *)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
        if (!c->Pin[i]) { Unmap(c); state[0] = 1; RegPut(dev, L"Q2qSpenState", REG_BINARY, state, sizeof(state)); return STATUS_INSUFFICIENT_RESOURCES; }
        c->SavedCfg[i] = READ_REGISTER_ULONG((PULONG)c->Pin[i]);
    }
    c->Mapped = TRUE;
    state[1] = c->SavedCfg[P_SDA] | (c->SavedCfg[P_SCL] << 16);
    state[2] = READ_REGISTER_ULONG((PULONG)(c->Pin[P_FWE] + 1)) | (READ_REGISTER_ULONG((PULONG)(c->Pin[P_IRQ] + 1)) << 8);
    /* gate: the digitizer pads are GPIO or qup10 and not driven by anyone */
    if (((c->SavedCfg[P_SDA] >> 2) & 0xF) > 1 || ((c->SavedCfg[P_SCL] >> 2) & 0xF) > 1 || ((c->SavedCfg[P_SDA] | c->SavedCfg[P_SCL]) & CFG_OE)) {
        state[0] = 2; Unmap(c); RegPut(dev, L"Q2qSpenState", REG_BINARY, state, sizeof(state)); return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    c->Bus.Sda = c->Pin[P_SDA]; c->Bus.Scl = c->Pin[P_SCL]; c->Bus.Released = 3;      /* pad pull-up, function 0, input */
    c->BusB.Sda = c->Pin[P_B_SDA]; c->BusB.Scl = c->Pin[P_B_SCL]; c->BusB.Released = 0; /* external pull-ups */
    c->QueryOk = FALSE;
    /* wacom avdd = s2mpb02 LDO11: off under Windows (pn1); 3.3 V as the DT, enabled here and disabled again at D0 exit */
    state[0] = 6;
    if (((c->SavedCfg[P_B_SDA] >> 2) & 0xF) == 0 && ((c->SavedCfg[P_B_SCL] >> 2) & 0xF) == 0 && BusIdle(&c->BusB)) {
        UCHAR id = 0;
        if (ReadReg(&c->BusB, SUB_PMIC, REG_ID, &id) && id == 0x90 && ReadReg(&c->BusB, SUB_PMIC, REG_L11, &c->L11Orig)) {
            state[0] = 7;
            if (c->L11Orig & LDO_EN) state[0] = 3;
            else if (WriteRegChecked(&c->BusB, SUB_PMIC, REG_L11, L11_3V3) && WriteRegChecked(&c->BusB, SUB_PMIC, REG_L11, LDO_EN | L11_3V3)) {
                LARGE_INTEGER t; t.QuadPart = -2000000;   /* 200 ms, the kernel's power-on delay */
                c->RailSet = TRUE; state[0] = 3;
                KeDelayExecutionThread(KernelMode, FALSE, &t);
            }
        }
        Line(&c->BusB, c->BusB.Sda, TRUE); Line(&c->BusB, c->BusB.Scl, TRUE);
    }
    if (state[0] == 3 && BusIdle(&c->Bus)) {
        for (tries = 0; tries < 10 && !c->QueryOk; tries++) {
            if (Recv(&c->Bus, WACOM, c->QueryRaw, Q2QSPEN_QUERY_SIZE) && Q2qSpenParseQuery(c->QueryRaw, &c->Query)) c->QueryOk = TRUE;
            else { LARGE_INTEGER t; t.QuadPart = -200000; KeDelayExecutionThread(KernelMode, FALSE, &t); }
        }
        state[3] = tries;
        if (c->QueryOk) { UCHAR cmd = 0x31; state[0] = Send(&c->Bus, WACOM, &cmd, 1) ? 0 : 5; }   /* COM_SAMPLERATE_START */
        else state[0] = 4;
    }
    RegPut(dev, L"Q2qSpenQuery", REG_BINARY, c->QueryRaw, Q2QSPEN_QUERY_SIZE);
    RegPut(dev, L"Q2qSpenState", REG_BINARY, state, sizeof(state));
    /* the device starts even if the digitizer did not answer: Q2qSpenState says why, the thread keeps reading the IRQ line */
    RtlZeroMemory(&c->State, sizeof(c->State));
    KeInitializeEvent(&c->StopEvent, NotificationEvent, FALSE);
    InitializeObjectAttributes(&oa, NULL, OBJ_KERNEL_HANDLE, NULL, NULL);
    status = PsCreateSystemThread(&h, THREAD_ALL_ACCESS, &oa, NULL, NULL, PollThread, dev);
    if (!NT_SUCCESS(status)) { Unmap(c); return status; }
    ObReferenceObjectByHandle(h, THREAD_ALL_ACCESS, *PsThreadType, KernelMode, (PVOID *)&c->Thread, NULL);
    ZwClose(h);
    c->Running = TRUE;
    return STATUS_SUCCESS;
}

static NTSTATUS EvtD0Exit(WDFDEVICE dev, WDF_POWER_DEVICE_STATE target)
{
    PDEVICE_CONTEXT c = GetCtx(dev);
    UNREFERENCED_PARAMETER(target);
    if (c->Running) {
        KeSetEvent(&c->StopEvent, IO_NO_INCREMENT, FALSE);
        KeWaitForSingleObject(c->Thread, Executive, KernelMode, FALSE, NULL);
        ObDereferenceObject(c->Thread);
        c->Thread = NULL;
        c->Running = FALSE;
    }
    if (c->Mapped && c->QueryOk) { UCHAR cmd = 0x30; Send(&c->Bus, WACOM, &cmd, 1); }   /* COM_SAMPLERATE_STOP */
    if (c->Mapped && c->RailSet) { WriteRegChecked(&c->BusB, SUB_PMIC, REG_L11, c->L11Orig); c->RailSet = FALSE; }
    RegPut(dev, L"Q2qSpenPackets", REG_DWORD, &c->Packets, 4);
    Unmap(c);
    return STATUS_SUCCESS;
}

/* ---------------- HID minidriver IOCTLs (MsHidKmdf passes them down to this filter) ---------------- */
static VOID CompleteWith(WDFREQUEST req, const VOID *data, size_t size)
{
    PVOID buf;
    size_t len;
    NTSTATUS st = WdfRequestRetrieveOutputBuffer(req, size, &buf, &len);
    if (NT_SUCCESS(st)) { RtlCopyMemory(buf, data, size); WdfRequestCompleteWithInformation(req, STATUS_SUCCESS, size); }
    else WdfRequestComplete(req, st);
}

static VOID EvtInternalIoctl(WDFQUEUE queue, WDFREQUEST req, size_t outLen, size_t inLen, ULONG code)
{
    WDFDEVICE dev = WdfIoQueueGetDevice(queue);
    PDEVICE_CONTEXT c = GetCtx(dev);
    NTSTATUS st;
    UNREFERENCED_PARAMETER(outLen);
    UNREFERENCED_PARAMETER(inLen);
    switch (code) {
    case IOCTL_HID_GET_DEVICE_DESCRIPTOR: {
        HID_DESCRIPTOR d;
        RtlZeroMemory(&d, sizeof(d));
        d.bLength = sizeof(d);
        d.bDescriptorType = HID_HID_DESCRIPTOR_TYPE;
        d.bcdHID = 0x0101;
        d.bNumDescriptors = 1;
        d.DescriptorList[0].bReportType = HID_REPORT_DESCRIPTOR_TYPE;
        d.DescriptorList[0].wReportLength = (USHORT)Q2qSpenReportDescriptorSize;
        CompleteWith(req, &d, sizeof(d));
        return;
    }
    case IOCTL_HID_GET_REPORT_DESCRIPTOR:
        CompleteWith(req, Q2qSpenReportDescriptor, Q2qSpenReportDescriptorSize);
        return;
    case IOCTL_HID_GET_DEVICE_ATTRIBUTES: {
        HID_DEVICE_ATTRIBUTES a;
        RtlZeroMemory(&a, sizeof(a));
        a.Size = sizeof(a);
        a.VendorID = 0x1209;        /* pid.codes test range: not Wacom's or Samsung's ids */
        a.ProductID = 0x0F36;
        a.VersionNumber = 0x0100;
        CompleteWith(req, &a, sizeof(a));
        return;
    }
    case IOCTL_HID_READ_REPORT:
        st = WdfRequestForwardToIoQueue(req, c->ReadQueue);
        if (!NT_SUCCESS(st)) WdfRequestComplete(req, st);
        return;
    default:
        WdfRequestComplete(req, STATUS_NOT_SUPPORTED);
        return;
    }
}

static NTSTATUS EvtDeviceAdd(WDFDRIVER driver, PWDFDEVICE_INIT init)
{
    WDF_PNPPOWER_EVENT_CALLBACKS pnp;
    WDF_OBJECT_ATTRIBUTES attr;
    WDF_IO_QUEUE_CONFIG qc;
    WDFDEVICE dev;
    WDFQUEUE q;
    NTSTATUS st;
    UNREFERENCED_PARAMETER(driver);

    WdfFdoInitSetFilter(init);
    WDF_PNPPOWER_EVENT_CALLBACKS_INIT(&pnp);
    pnp.EvtDeviceD0Entry = EvtD0Entry;
    pnp.EvtDeviceD0Exit = EvtD0Exit;
    WdfDeviceInitSetPnpPowerEventCallbacks(init, &pnp);
    WDF_OBJECT_ATTRIBUTES_INIT_CONTEXT_TYPE(&attr, DEVICE_CONTEXT);
    st = WdfDeviceCreate(&init, &attr, &dev);
    if (!NT_SUCCESS(st)) return st;
    WDF_IO_QUEUE_CONFIG_INIT_DEFAULT_QUEUE(&qc, WdfIoQueueDispatchParallel);
    qc.EvtIoInternalDeviceControl = EvtInternalIoctl;
    st = WdfIoQueueCreate(dev, &qc, WDF_NO_OBJECT_ATTRIBUTES, &q);
    if (!NT_SUCCESS(st)) return st;
    WDF_IO_QUEUE_CONFIG_INIT(&qc, WdfIoQueueDispatchManual);
    return WdfIoQueueCreate(dev, &qc, WDF_NO_OBJECT_ATTRIBUTES, &GetCtx(dev)->ReadQueue);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT object, PUNICODE_STRING path)
{
    WDF_DRIVER_CONFIG config;
    WDF_DRIVER_CONFIG_INIT(&config, EvtDeviceAdd);
    return WdfDriverCreate(object, path, WDF_NO_OBJECT_ATTRIBUTES, &config, WDF_NO_HANDLE);
}
