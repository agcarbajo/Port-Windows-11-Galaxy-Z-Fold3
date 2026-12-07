/* SPDX-License-Identifier: GPL-2.0-only
 * q2qapr (2026-12-06, microphone front, plan step 2): one-shot APR link probe from Windows to the Samsung Elite ADSP.
 *
 * GLINK client contract (static analysis of qcpmicglink8350.sys, the BSP's PMIC_RTR_ADSP_APPS client; same GUIDs in
 * qcadcm, qcipcrouter, qcdiagrouter, qcadsprpc...):
 *   - device interface class {f9d15453-8335-434c-aa72-fcd925f135f3} (qcglink), opened by symbolic link;
 *   - IRP_MN_QUERY_INTERFACE {dc424aec-4d0f-4a41-8ea6-b33f4ccadf28}, Size 0xC0, Version 1: INTERFACE header (0x20) then
 *     the Qualcomm glink API in its usual order: +0x20 register_link_state_cb, +0x28 deregister, +0x30 glink_open,
 *     +0x38 glink_close, +0x40 glink_tx, +0x48 glink_txv, +0x50 glink_queue_rx_intent, +0x58 glink_rx_done, ...
 *   - glink_open_config: transport "SMEM", remote_ss "lpass", name, options, priv, then the callbacks
 *     +0x28 notify_rx(h, priv, pkt_priv, ptr, size, intent_used) (client calls rx_done(h, ptr, TRUE)),
 *     +0x48 notify_state(h, priv, event) (0 CONNECTED, 1 LOCAL_DISCONNECTED, 2 REMOTE_DISCONNECTED),
 *     +0x50 notify_rx_intent_req(h, priv, size) -> queue_rx_intent, +0x58 notify_rx_intent; the other slots
 *     (+0x30 rxv, +0x38, +0x40, +0x60..+0x70) get recorders that do not dereference their arguments.
 * Channel: "apr_audio_svc" on the lpass edge (string in the Samsung ADSP image next to apr_voice_svc; the Linux apr
 * driver binds the same rpmsg channel).
 * APR (include/linux/soc/qcom/apr.h, sound/soc/qcom/qdsp6/q6core.c, GPL-2.0): 20-byte header, hdr_field 0x250
 * (SEQ_CMD, 5 words, ver 0), APPS domain 5 -> ADSP domain 4, service ADSP_CORE 3. Read-only queries only:
 *   AVCS_CMD_ADSP_EVENT_GET_STATE 0x0001290C (rsp 0x0001290D, payload u32 state, 1 = ready), polled up to 8 s,
 *   AVCS_CMD_GET_FWK_VERSION 0x0001292C (rsp 0x0001292D: build versions + service list),
 *   AVCS_GET_VERSIONS 0x00012905 (rsp 0x00012906).
 * Everything runs inside DriverEntry: open, wait CONNECTED, queue intents, queries, close, wait LOCAL_DISCONNECTED.
 * Unload is only allowed when the close was confirmed (no callback can arrive afterwards).
 * v11 (ap15): I2C step (bit-bang to the main/sub s2mpb02 PMICs, as q2qspen) for the DMIC supply search.
 * v10 (ap11): the ap8-ap10 "stall after 49 reads" was this driver: the engine stopped noting replies after 64 packets
 *     (MAX_RXI); reply table 4096, READ_DONE matched before the table check, 4096 result pairs, 16 KB MMIO blob.
 * v9 (ap10): SMEM step (READ-ONLY item lookup in the global partition: ADSP failure reason, item 423).
 * v8 (ap9): one extra 4 KB rx intent queued per received packet (ap8 stalled after 76 replies).
 * v7 (ap7): ASMREAD step (ASM capture reads into the shared buffer, level per read, PCM file), save of reply word 1.
 * v6 (ap6): cleanup MMIO allowed when MMIO already worked in the run; 800 result pairs.
 * v5 (ap5): APR step header 16 bytes (second patch), SHMEM/SHMDUMP steps for the AFE shared-memory test.
 * v4 (ap4): reply payload at the header length of hdr_field (ap3: ADSP replies carry 32-byte headers).
 * v3 (ap3): +0x30/+0x38 NULL as in qcpmicglink (ap2: no notify_rx with them set), remote intents only counted.
 * v2 (2026-12-06, after ap1): when the service key has Parameters\Script (REG_BINARY), the AVCS queries are replaced by
 * that step script (q2qapr_engine.inc, compiled by scripts/q2qapr_script.py); MMIO records go to the value "Mmio".
 * Results: VOLATILE key Services\Q2qApr\Dump: "Regs" (id, value) pairs and "Rx" (each received packet as u32 length +
 * up to 256 bytes). Only a trial hook starts it.
 */
#include <ntddk.h>
#include <initguid.h>

DEFINE_GUID(GUID_Q2Q_GLINK_CLASS, 0xf9d15453, 0x8335, 0x434c, 0xaa, 0x72, 0xfc, 0xd9, 0x25, 0xf1, 0x35, 0xf3);
DEFINE_GUID(GUID_Q2Q_GLINK_IF, 0xdc424aec, 0x4d0f, 0x4a41, 0x8e, 0xa6, 0xb3, 0x3f, 0x4c, 0xca, 0xdf, 0x28);

#define GLINK_IF_SIZE      0xC0
#define GLINK_IF_VERSION   1
#define GLINK_TX_REQ_INTENT 1
#define EV_CONNECTED       0
#define EV_LOCAL_DISC      1
#define EV_REMOTE_DISC     2

#define APR_HDR_FIELD_SEQ  0x0250
#define APR_DOMAIN_ADSP    4
#define APR_DOMAIN_APPS    5
#define APR_SVC_CORE       3
#define AVCS_GET_STATE     0x0001290Cu
#define AVCS_GET_STATE_RSP 0x0001290Du
#define AVCS_GET_FWK       0x0001292Cu
#define AVCS_GET_VERSIONS  0x00012905u
#define APR_BASIC_RSP      0x000110E8u

#define MAX_PAIRS          4096
#define RX_KEEP            256
#define RX_BLOB            (24 * (RX_KEEP + 4))
#define INTENT_SIZE        4096
#define INTENT_COUNT       8

typedef LONG (*GLINK_OPEN)(PVOID cfg, PVOID *handle);
typedef LONG (*GLINK_CLOSE)(PVOID handle);
typedef LONG (*GLINK_TX)(PVOID handle, PVOID pkt_priv, PVOID data, SIZE_T size, ULONG options);
typedef LONG (*GLINK_QUEUE_RX_INTENT)(PVOID handle, PVOID pkt_priv, SIZE_T size);
typedef LONG (*GLINK_RX_DONE)(PVOID handle, PVOID ptr, BOOLEAN reuse);

typedef struct {
    USHORT Size;
    USHORT Version;
    PVOID Context;
    PINTERFACE_REFERENCE InterfaceReference;
    PINTERFACE_DEREFERENCE InterfaceDereference;
    PVOID Fn[20];
} Q2Q_GLINK_IF;

typedef struct {
    const char *Transport;
    const char *RemoteSs;
    const char *Name;
    ULONG Options;
    ULONG Pad;
    PVOID Priv;
    PVOID Cb[11];   /* +0x28 .. +0x78 */
} Q2Q_OPEN_CFG;

#pragma pack(push, 1)
typedef struct {
    USHORT HdrField;
    USHORT PktSize;
    UCHAR SrcSvc, SrcDomain;
    USHORT SrcPort;
    UCHAR DestSvc, DestDomain;
    USHORT DestPort;
    ULONG Token;
    ULONG Opcode;
} APR_HDR;
#pragma pack(pop)

static Q2Q_GLINK_IF If;
static Q2Q_OPEN_CFG Cfg;
static PVOID Handle;
static KSPIN_LOCK Lock;
static KEVENT EvConnected, EvLocalDisc, EvRx;
static ULONG Pairs[2 * MAX_PAIRS];
static ULONG PairCount;
static UCHAR RxBlob[RX_BLOB];
static ULONG RxUsed, RxCount, LastRxOpcode, LastState, StateReady;
static APR_HDR TxPkt[8];
static ULONG TxNext;
static volatile LONG CloseConfirmed;
static ULONG ExtraIntents;

static const char Transport[] = "SMEM";
static const char Remote[] = "lpass";
static const char Channel[] = "apr_audio_svc";
static PUNICODE_STRING SvcPath;

static VOID Put(ULONG id, ULONG value)
{
    KIRQL irql;
    KeAcquireSpinLock(&Lock, &irql);
    if (PairCount < MAX_PAIRS) {
        Pairs[PairCount * 2] = id;
        Pairs[PairCount * 2 + 1] = value;
        PairCount++;
    }
    KeReleaseSpinLock(&Lock, irql);
}

static VOID SleepMs(ULONG ms)
{
    LARGE_INTEGER t;
    t.QuadPart = -(LONGLONG)ms * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

static NTSTATUS WaitMs(PKEVENT ev, ULONG ms)
{
    LARGE_INTEGER t;
    t.QuadPart = -(LONGLONG)ms * 10000;
    return KeWaitForSingleObject(ev, Executive, KernelMode, FALSE, &t);
}

static VOID NoteRx(const UCHAR *ptr, SIZE_T size);

/* ---- GLINK callbacks (any IRQL <= DISPATCH; no pageable code, no argument dereference except our own priv / rx data) */
static VOID CbRx(PVOID h, PVOID priv, PVOID pkt_priv, PVOID ptr, SIZE_T size, SIZE_T intent_used)
{
    KIRQL irql;
    ULONG keep = (ULONG)(size < RX_KEEP ? size : RX_KEEP);
    UNREFERENCED_PARAMETER(priv);
    UNREFERENCED_PARAMETER(pkt_priv);
    UNREFERENCED_PARAMETER(intent_used);
    KeAcquireSpinLock(&Lock, &irql);
    RxCount++;
    if (ptr && size >= sizeof(APR_HDR)) {
        const APR_HDR *hdr = (const APR_HDR *)ptr;
        LastRxOpcode = hdr->Opcode;
        ULONG hl = ((hdr->HdrField >> 4) & 0xF) * 4;   /* ap3: the ADSP answers with 8-word (32-byte) headers, version 1 */
        if (hdr->Opcode == AVCS_GET_STATE_RSP && hl >= sizeof(APR_HDR) && size >= hl + 4) {
            LastState = *(const ULONG *)((const UCHAR *)ptr + hl);
            StateReady = 1;
        }
    }
    if (ptr) NoteRx((const UCHAR *)ptr, size);
    if (ptr && RxUsed + 4 + keep <= RX_BLOB) {
        *(ULONG *)(RxBlob + RxUsed) = (ULONG)size;
        RtlCopyMemory(RxBlob + RxUsed + 4, ptr, keep);
        RxUsed += 4 + ((keep + 3) & ~3u);
    }
    KeReleaseSpinLock(&Lock, irql);
    KeSetEvent(&EvRx, IO_NO_INCREMENT, FALSE);
    if (ptr && If.Fn[7]) ((GLINK_RX_DONE)If.Fn[7])(h, ptr, TRUE);
    /* v8 (ap8: replies stopped after 76 packets with no intent request): top up one fresh intent per received packet */
    if (If.Fn[6] && ExtraIntents < 4000) { ExtraIntents++; ((GLINK_QUEUE_RX_INTENT)If.Fn[6])(h, NULL, INTENT_SIZE); }
}

static VOID CbState(PVOID h, PVOID priv, ULONG_PTR event)
{
    UNREFERENCED_PARAMETER(h);
    UNREFERENCED_PARAMETER(priv);
    Put(0x40, (ULONG)event);
    if (event == EV_CONNECTED) KeSetEvent(&EvConnected, IO_NO_INCREMENT, FALSE);
    if (event == EV_LOCAL_DISC) { CloseConfirmed = 1; KeMemoryBarrier(); KeSetEvent(&EvLocalDisc, IO_NO_INCREMENT, FALSE); }
}

static BOOLEAN CbRxIntentReq(PVOID h, PVOID priv, SIZE_T size)
{
    LONG r = -1;
    UNREFERENCED_PARAMETER(priv);
    if (If.Fn[6]) r = ((GLINK_QUEUE_RX_INTENT)If.Fn[6])(h, NULL, size);
    Put(0x41, (ULONG)size);
    Put(0x45, (ULONG)r);
    return r == 0;
}

#define RECORDER(name, id) \
    static VOID name(PVOID h, PVOID priv, ULONG_PTR a, ULONG_PTR b, ULONG_PTR c) \
    { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(priv); UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(c); Put(id, (ULONG)a); }
RECORDER(CbTxDone, 0x43)       /* +0x40 (tx_done: a = pkt_priv) */
static volatile LONG RemoteIntents, Slot38Calls, RxvCalls;
static VOID CbRxIntent(PVOID h, PVOID priv, ULONG_PTR a, ULONG_PTR b, ULONG_PTR c)
{ UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(priv); UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(c); RemoteIntents++; }   /* +0x58: counted only (ap2: hundreds) */
RECORDER(CbSigs, 0x48)         /* +0x60 */
RECORDER(CbRxAbort, 0x49)      /* +0x68 */
RECORDER(CbTxAbort, 0x4A)      /* +0x70 */

static LONG SendCore(ULONG opcode, ULONG token)
{
    APR_HDR *p = &TxPkt[TxNext++ & 7];
    LONG r = -1;
    ULONG attempt;
    RtlZeroMemory(p, sizeof(*p));
    p->HdrField = APR_HDR_FIELD_SEQ;
    p->PktSize = sizeof(APR_HDR);
    p->SrcSvc = APR_SVC_CORE;
    p->SrcDomain = APR_DOMAIN_APPS;
    p->DestSvc = APR_SVC_CORE;
    p->DestDomain = APR_DOMAIN_ADSP;
    p->Token = token;
    p->Opcode = opcode;
    for (attempt = 0; attempt < 3; attempt++) {
        r = ((GLINK_TX)If.Fn[4])(Handle, (PVOID)(ULONG_PTR)token, p, sizeof(*p), GLINK_TX_REQ_INTENT);
        if (r == 0) break;
        SleepMs(200);
    }
    Put(0x30, token);
    Put(0x31, (ULONG)r);
    return r;
}

#include "q2qapr_engine.inc"

static NTSTATUS QueryGlinkInterface(PDEVICE_OBJECT dev, PFILE_OBJECT file)
{
    KEVENT done;
    IO_STATUS_BLOCK iosb;
    PIRP irp;
    PIO_STACK_LOCATION sp;
    NTSTATUS status;

    KeInitializeEvent(&done, NotificationEvent, FALSE);
    irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, dev, NULL, 0, NULL, &done, &iosb);
    if (!irp) return STATUS_INSUFFICIENT_RESOURCES;
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    sp = IoGetNextIrpStackLocation(irp);
    sp->MinorFunction = IRP_MN_QUERY_INTERFACE;
    sp->FileObject = file;
    sp->Parameters.QueryInterface.InterfaceType = &GUID_Q2Q_GLINK_IF;
    sp->Parameters.QueryInterface.Size = GLINK_IF_SIZE;
    sp->Parameters.QueryInterface.Version = GLINK_IF_VERSION;
    sp->Parameters.QueryInterface.Interface = (PINTERFACE)&If;
    sp->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    status = IoCallDriver(dev, irp);
    if (status == STATUS_PENDING) {
        KeWaitForSingleObject(&done, Executive, KernelMode, FALSE, NULL);
        status = iosb.Status;
    }
    return status;
}

static ULONG Run(VOID)
{
    PWSTR links = NULL;
    UNICODE_STRING link;
    PFILE_OBJECT file = NULL;
    PDEVICE_OBJECT dev = NULL;
    NTSTATUS status;
    LONG r;
    ULONG result = 1, i, n;

    status = IoGetDeviceInterfaces(&GUID_Q2Q_GLINK_CLASS, NULL, 0, &links);
    Put(0x10, (ULONG)status);
    if (!NT_SUCCESS(status) || !links || !links[0]) { if (links) ExFreePool(links); return 2; }
    for (n = 0, i = 0; links[i]; n++) i += (ULONG)wcslen(links + i) + 1;
    Put(0x11, n);
    RtlInitUnicodeString(&link, links);
    status = IoGetDeviceObjectPointer(&link, FILE_READ_DATA, &file, &dev);
    Put(0x12, (ULONG)status);
    ExFreePool(links);
    if (!NT_SUCCESS(status)) return 3;

    RtlZeroMemory(&If, sizeof(If));
    status = QueryGlinkInterface(dev, file);
    Put(0x13, (ULONG)status);
    Put(0x14, ((ULONG)If.Size << 16) | If.Version);
    /* ap1: qcglink answers Size 0xC0 with Version 0 (it does not write the field back): accept 0 or 1 */
    for (i = 0; i < 12; i++) Put(0x18 + i, (ULONG)(ULONG_PTR)If.Fn[i]);
    Put(0x17, (ULONG)(ULONG_PTR)If.InterfaceDereference);
    if (!NT_SUCCESS(status) || If.Size != GLINK_IF_SIZE || If.Version > GLINK_IF_VERSION ||
        !If.Fn[2] || !If.Fn[3] || !If.Fn[4] || !If.Fn[6] || !If.Fn[7]) {
        if (NT_SUCCESS(status) && If.InterfaceDereference) If.InterfaceDereference(If.Context);
        ObDereferenceObject(file);
        return 4;
    }

    RtlZeroMemory(&Cfg, sizeof(Cfg));
    Cfg.Transport = Transport;
    Cfg.RemoteSs = Remote;
    Cfg.Name = Channel;
    Cfg.Options = 0;
    Cfg.Priv = &Cfg;
    Cfg.Cb[0] = (PVOID)CbRx;          /* +0x28 */
    /* ap2: with +0x30 (rxv) and +0x38 set, no reply ever reached notify_rx and +0x38 was called after every remote
       intent: leave both NULL exactly as the BSP client (qcpmicglink) does */
    Cfg.Cb[1] = NULL;                 /* +0x30 rxv */
    Cfg.Cb[2] = NULL;                 /* +0x38 */
    Cfg.Cb[3] = (PVOID)CbTxDone;      /* +0x40 */
    Cfg.Cb[4] = (PVOID)CbState;       /* +0x48 */
    Cfg.Cb[5] = (PVOID)CbRxIntentReq; /* +0x50 */
    Cfg.Cb[6] = (PVOID)CbRxIntent;    /* +0x58 */
    Cfg.Cb[7] = (PVOID)CbSigs;        /* +0x60 */
    Cfg.Cb[8] = (PVOID)CbRxAbort;     /* +0x68 */
    Cfg.Cb[9] = (PVOID)CbTxAbort;     /* +0x70 */
    Cfg.Cb[10] = NULL;                /* +0x78 (zero in the BSP client) */
    Handle = NULL;
    r = ((GLINK_OPEN)If.Fn[2])(&Cfg, &Handle);
    Put(0x20, (ULONG)r);
    if (r != 0 || !Handle) {
        /* open failed: no channel, no callbacks */
        CloseConfirmed = 1; KeMemoryBarrier();
        result = 5;
        goto deref;
    }
    status = WaitMs(&EvConnected, 10000);
    Put(0x21, (ULONG)status);
    if (status != STATUS_SUCCESS) { result = 6; goto close; }
    for (i = 0; i < INTENT_COUNT; i++) {
        r = ((GLINK_QUEUE_RX_INTENT)If.Fn[6])(Handle, NULL, INTENT_SIZE);
        if (r != 0) { Put(0x22, (ULONG)r); break; }
    }
    Put(0x23, i);

    if (ReadScript(SvcPath)) {
        ULONG f = RunScript();
        result = f ? 0x100 + f : (RxCount ? 0 : 7);
        SleepMs(200);
        goto close;
    }
    /* AVCS state, polled until ready (audio PD may come up after the root PD) */
    for (i = 0; i < 8; i++) {
        KeClearEvent(&EvRx);
        SendCore(AVCS_GET_STATE, 0x100 + i);
        WaitMs(&EvRx, 1000);
        SleepMs(50);
        if (StateReady && LastState == 1) break;
        if (i < 7) SleepMs(1000);
    }
    Put(0x32, StateReady);
    Put(0x33, LastState);
    Put(0x34, LastRxOpcode);
    KeClearEvent(&EvRx);
    SendCore(AVCS_GET_FWK, 0x200);
    WaitMs(&EvRx, 2000);
    SleepMs(200);
    KeClearEvent(&EvRx);
    SendCore(AVCS_GET_VERSIONS, 0x300);
    WaitMs(&EvRx, 2000);
    SleepMs(500);
    result = RxCount ? 0 : 7;

close:
    r = ((GLINK_CLOSE)If.Fn[3])(Handle);
    Put(0x50, (ULONG)r);
    if (r == 0) {
        status = WaitMs(&EvLocalDisc, 5000);
        Put(0x51, (ULONG)status);
    }
deref:
    Put(0x44, RxCount);
    Put(0x4B, (ULONG)RemoteIntents);
    Put(0x4C, ExtraIntents);
    Put(0x52, (ULONG)CloseConfirmed);
    ShmRelease(CloseConfirmed != 0);
    SavePcm();
    if (CloseConfirmed) {
        if (If.InterfaceDereference) If.InterfaceDereference(If.Context);
        ObDereferenceObject(file);
    }
    return result;
}

DRIVER_INITIALIZE DriverEntry;
static DRIVER_UNLOAD Unload;

static VOID Unload(PDRIVER_OBJECT object)
{
    UNREFERENCED_PARAMETER(object);
}

NTSTATUS DriverEntry(PDRIVER_OBJECT object, PUNICODE_STRING path)
{
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qApr\\Dump");
    UNICODE_STRING value = RTL_CONSTANT_STRING(L"Regs");
    UNICODE_STRING rx_name = RTL_CONSTANT_STRING(L"Rx");
    UNICODE_STRING count_name = RTL_CONSTANT_STRING(L"Count");
    UNICODE_STRING mmio_name = RTL_CONSTANT_STRING(L"Mmio");
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    ULONG result, disposition = 0;
    NTSTATUS status;

    SvcPath = path;
    RxInfoCount = 0;
    MmioUsed = 0;
    TxBufNext = 0;
    Shm = NULL; ShmSize = ShmMapped = ShmUnmapped = 0;
    KeInitializeSpinLock(&Lock);
    KeInitializeEvent(&EvConnected, NotificationEvent, FALSE);
    KeInitializeEvent(&EvLocalDisc, NotificationEvent, FALSE);
    KeInitializeEvent(&EvRx, NotificationEvent, FALSE);
    PairCount = 0;
    RxUsed = RxCount = LastRxOpcode = LastState = StateReady = 0;
    TxNext = 0;
    CloseConfirmed = 0;
    ExtraIntents = 0;
    result = Run();
    Put(0x01, result);
    /* unload only when no GLINK callback can still reach this image */
    object->DriverUnload = CloseConfirmed ? Unload : NULL;
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    status = ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL, REG_OPTION_VOLATILE, &disposition);
    if (NT_SUCCESS(status)) {
        status = ZwSetValueKey(key, &value, 0, REG_BINARY, Pairs, PairCount * 8);
        ZwSetValueKey(key, &rx_name, 0, REG_BINARY, RxBlob, RxUsed);
        ZwSetValueKey(key, &mmio_name, 0, REG_BINARY, MmioBlob, MmioUsed);
        ZwSetValueKey(key, &count_name, 0, REG_DWORD, &PairCount, sizeof(PairCount));
        ZwClose(key);
    }
    return STATUS_SUCCESS;
}
