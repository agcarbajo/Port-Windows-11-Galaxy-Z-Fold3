/* SPDX-License-Identifier: GPL-2.0-only
 * q2qmic APR session (2026-12-07, microphone front): the capture engine of the q2qmic WaveRT miniport.
 *
 * Same GLINK client and step engine as the one-shot probe src/q2qapr (q2qapr.c, q2qapr_engine.inc; contract and history there):
 * channel "apr_audio_svc" on the lpass edge through the qcglink client interface. One capture session = one system thread:
 * open the channel, run the compiled session script (q2qmic_script.h, made by scripts/build_q2qmic.py from scripts/q2qapr_script.py:
 * the verified ap17 sequence = AVCS ready, LPASS hw votes, VA/TX clocks, codec on for DMIC1 -> TX DEC0, CODEC_DMA config of
 * TX_CDC_DMA_TX_3 0xB037, 8 KB shared buffer, ASM open_read + ADM COPP + matrix + AFE start + enc cfg + map + run, then the
 * STREAM step, then the cleanup in reverse), close the channel, free the buffer when the ADSP no longer maps it.
 * STREAM (op 12, only in this driver): NBUF reads of BYTES each are kept queued in the ADSP (buffer i at Shm + i * STRIDE, token
 * STREAM_TOKEN + i); each ASM_DATA_EVENT_READ_DONE_V2 is copied to the WaveRT sink (Q2qMicSink) and its buffer re-queued, until the
 * miniport asks to stop or no read completes for 2 s.
 * Differences from q2qapr: the extra rx intent per received packet stops after INTENT_TOP_MAX (q2qapr tops up to 4000; with
 * rx_done(reuse) the intents come back, and notify_rx_intent_req still queues one on request); reply table reset after the stream so
 * the cleanup finds its replies; results in the VOLATILE key Services\q2qmic\Dump (Regs pairs, Live counters).
 * 0.1.1 (2026-12-07, after am3: very low and a seam every 20 ms in the endpoint path, none in the probe PCM): raw frames of the
 * first ~10 s saved per session for comparison; DEC0 gain from the generated script (+40 dB); WaveRT buffer at least 200 ms.
 * If the channel close is not confirmed, no new session starts and the driver is made non-unloadable (a callback could still come).
 */
#include <ntddk.h>
#include <initguid.h>

#define Q2Q_ENGINE_STREAM 1

DEFINE_GUID(GUID_Q2Q_GLINK_CLASS, 0xf9d15453, 0x8335, 0x434c, 0xaa, 0x72, 0xfc, 0xd9, 0x25, 0xf1, 0x35, 0xf3);
DEFINE_GUID(GUID_Q2Q_GLINK_IF, 0xdc424aec, 0x4d0f, 0x4a41, 0x8e, 0xa6, 0xb3, 0x3f, 0x4c, 0xca, 0xdf, 0x28);

#define GLINK_IF_SIZE      0xC0
#define GLINK_IF_VERSION   1
#define GLINK_TX_REQ_INTENT 1
#define EV_CONNECTED       0
#define EV_LOCAL_DISC      1

#define APR_HDR_FIELD_SEQ  0x0250
#define APR_DOMAIN_ADSP    4
#define APR_DOMAIN_APPS    5
#define APR_SVC_CORE       3
#define AVCS_GET_STATE     0x0001290Cu
#define AVCS_GET_STATE_RSP 0x0001290Du
#define APR_BASIC_RSP      0x000110E8u

#define MAX_PAIRS          4096
#define INTENT_SIZE        4096
#define INTENT_COUNT       8
#define INTENT_TOP_MAX     256
#define STREAM_TOKEN       0x9000u
#define STREAM_MAXBUF      8
#define DONE_RING          32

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
    PVOID Cb[11];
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

void Q2qMicSink(const UCHAR *pcm, ULONG bytes);   /* q2qmic.cpp */

static Q2Q_GLINK_IF If;
static Q2Q_OPEN_CFG Cfg;
static PVOID Handle;
static KSPIN_LOCK Lock;
static KEVENT EvConnected, EvLocalDisc, EvRx, EvDone;
static ULONG Pairs[2 * MAX_PAIRS];
static ULONG PairCount;
static ULONG RxCount, LastRxOpcode, LastState, StateReady;
static APR_HDR TxPkt[8];
static ULONG TxNext;
static volatile LONG CloseConfirmed;
static ULONG ExtraIntents;
static volatile LONG RemoteIntents;

/* stream state */
typedef struct { ULONG Token, W[6]; } DONE_EVT;
static DONE_EVT DoneRing[DONE_RING];
static ULONG DoneHead, DoneTail;
static volatile LONG StreamActive, StopRequested;
static ULONG Live[16];   /* 0 sessions, 1 frames, 2 bytes, 3 last peak, 4 last mean square, 5 read errors, 6 timeouts, 7 last result,
                            8 intent requests, 9 extra intents, 10 rx count, 11 dropped completions, 12 close unconfirmed */

/* session control */
static FAST_MUTEX CtlMutex;
static PETHREAD SessionThread;
static volatile LONG Poisoned;
static PDRIVER_OBJECT DrvObj;

static const char Transport[] = "SMEM";
static const char Remote[] = "lpass";
static const char Channel[] = "apr_audio_svc";

#include "q2qmic_script.h"   /* static const UCHAR SessionScript[] (generated) */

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

static VOID CbRx(PVOID h, PVOID priv, PVOID pkt_priv, PVOID ptr, SIZE_T size, SIZE_T intent_used)
{
    KIRQL irql;
    BOOLEAN done = FALSE;
    UNREFERENCED_PARAMETER(priv);
    UNREFERENCED_PARAMETER(pkt_priv);
    UNREFERENCED_PARAMETER(intent_used);
    KeAcquireSpinLock(&Lock, &irql);
    RxCount++;
    if (ptr && size >= sizeof(APR_HDR)) {
        const APR_HDR *hdr = (const APR_HDR *)ptr;
        ULONG hl = ((hdr->HdrField >> 4) & 0xF) * 4;
        if (hl < sizeof(APR_HDR)) hl = sizeof(APR_HDR);
        LastRxOpcode = hdr->Opcode;
        if (hdr->Opcode == AVCS_GET_STATE_RSP && size >= hl + 4) {
            LastState = *(const ULONG *)((const UCHAR *)ptr + hl);
            StateReady = 1;
        }
        if (hdr->Opcode == 0x00010D9Au && StreamActive && hdr->Token - STREAM_TOKEN < STREAM_MAXBUF && size >= hl + 24) {
            if (DoneHead - DoneTail < DONE_RING) {
                DONE_EVT *e = &DoneRing[DoneHead % DONE_RING];
                e->Token = hdr->Token;
                RtlCopyMemory(e->W, (const UCHAR *)ptr + hl, 24);
                DoneHead++;
                done = TRUE;
            } else Live[11]++;
        }
    }
    if (ptr) NoteRx((const UCHAR *)ptr, size);
    KeReleaseSpinLock(&Lock, irql);
    KeSetEvent(&EvRx, IO_NO_INCREMENT, FALSE);
    if (done) KeSetEvent(&EvDone, IO_NO_INCREMENT, FALSE);
    if (ptr && If.Fn[7]) ((GLINK_RX_DONE)If.Fn[7])(h, ptr, TRUE);
    if (If.Fn[6] && ExtraIntents < INTENT_TOP_MAX) { ExtraIntents++; ((GLINK_QUEUE_RX_INTENT)If.Fn[6])(h, NULL, INTENT_SIZE); }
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
    Live[8]++;
    Put(0x41, (ULONG)size);
    Put(0x45, (ULONG)r);
    return r == 0;
}

#define RECORDER(name, id) \
    static VOID name(PVOID h, PVOID priv, ULONG_PTR a, ULONG_PTR b, ULONG_PTR c) \
    { UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(priv); UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(c); Put(id, (ULONG)a); }
RECORDER(CbTxDone, 0x43)
RECORDER(CbSigs, 0x48)
RECORDER(CbRxAbort, 0x49)
RECORDER(CbTxAbort, 0x4A)
static VOID CbRxIntent(PVOID h, PVOID priv, ULONG_PTR a, ULONG_PTR b, ULONG_PTR c)
{ UNREFERENCED_PARAMETER(h); UNREFERENCED_PARAMETER(priv); UNREFERENCED_PARAMETER(a); UNREFERENCED_PARAMETER(b); UNREFERENCED_PARAMETER(c); RemoteIntents++; }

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

#pragma warning(push)
#pragma warning(disable: 4505)   /* engine helpers this driver does not use (ReadScript, SavePcm, ...) */
#include "..\q2qapr\q2qapr_engine.inc"
#pragma warning(pop)

/* ---- STREAM step: data = u32 bytes, u32 nbuf, u32 stride, u16 handle_slot, u16 rsvd, ASM_DATA_CMD_READ_V2 template (40 B) ---- */
static LONG StreamQueue(UCHAR *tmpl, ULONG plen, ULONG idx, ULONG stride, ULONG bytes, USHORT hslot, ULONG seq)
{
    UCHAR *pkt = TxBuf[TxBufNext++ & 15];
    APR_HDR *h = (APR_HDR *)pkt;
    ULONG lsw = Slot[6] + idx * stride;
    RtlCopyMemory(pkt, tmpl, plen);
    h->Token = STREAM_TOKEN + idx;
    RtlCopyMemory(pkt + 20, &lsw, 4);
    RtlCopyMemory(pkt + 28, &Slot[hslot], 4);
    RtlCopyMemory(pkt + 32, &bytes, 4);
    RtlCopyMemory(pkt + 36, &seq, 4);
    return ((GLINK_TX)If.Fn[4])(Handle, (PVOID)(ULONG_PTR)h->Token, pkt, plen, GLINK_TX_REQ_INTENT);
}

static BOOLEAN DoStream(const UCHAR *d, ULONG len)
{
    static UCHAR tmpl[64];
    ULONG bytes, nbuf, stride, plen, i, seq = 0, idle = 0, frames = 0;
    USHORT hslot;
    KIRQL irql;
    BOOLEAN ok = TRUE;
    LONG tx;

    if (len < 16 + 40 || !Shm) return FALSE;
    RtlCopyMemory(&bytes, d, 4);
    RtlCopyMemory(&nbuf, d + 4, 4);
    RtlCopyMemory(&stride, d + 8, 4);
    RtlCopyMemory(&hslot, d + 12, 2);
    plen = len - 16;
    if (plen > sizeof(tmpl) || plen < 40 || nbuf == 0 || nbuf > STREAM_MAXBUF || hslot >= 8 || bytes == 0 || (bytes & 1) ||
        bytes > stride || stride * nbuf > ShmSize) return FALSE;
    RtlCopyMemory(tmpl, d + 16, plen);
    KeAcquireSpinLock(&Lock, &irql);
    DoneHead = DoneTail = 0;
    StreamActive = 1;
    KeReleaseSpinLock(&Lock, irql);
    for (i = 0; i < nbuf; i++) {
        tx = StreamQueue(tmpl, plen, i, stride, bytes, hslot, seq++);
        if (tx != 0) { Put(0x83, (ULONG)tx); ok = FALSE; break; }
    }
    while (ok && !StopRequested) {
        DONE_EVT e = { 0 };
        BOOLEAN got = FALSE;
        KeAcquireSpinLock(&Lock, &irql);
        if (DoneTail != DoneHead) { e = DoneRing[DoneTail % DONE_RING]; DoneTail++; got = TRUE; }
        else KeClearEvent(&EvDone);
        KeReleaseSpinLock(&Lock, irql);
        if (!got) {
            if (WaitMs(&EvDone, 100) == STATUS_TIMEOUT) {
                idle += 100;
                if (idle >= 2000) { Live[6]++; Put(0x84, frames); ok = FALSE; }
            }
            continue;
        }
        idle = 0;
        i = e.Token - STREAM_TOKEN;
        /* read done: status W[0], buf lsw W[1], msw W[2], handle W[3], enc_framesize W[4], offset W[5] */
        if (e.W[0] == 0 && e.W[4] <= bytes && e.W[5] <= bytes - e.W[4]) {
            const UCHAR *pcm = Shm + i * stride + e.W[5];
            ULONG k, n = e.W[4] / 2, peak = 0;
            ULONGLONG sq = 0;
            KeMemoryBarrier();
            for (k = 0; k < n; k++) {
                LONG v = ((const SHORT *)pcm)[k];
                ULONG a = (ULONG)(v < 0 ? -v : v);
                if (a > peak) peak = a;
                sq += (ULONGLONG)(v * v);
            }
            Q2qMicSink(pcm, e.W[4]);
            if (!Pcm) { Pcm = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, PCM_MAX, 'rpaQ'); PcmUsed = 0; }
            if (Pcm && PcmUsed + e.W[4] <= PCM_MAX) { RtlCopyMemory(Pcm + PcmUsed, pcm, e.W[4]); PcmUsed += e.W[4]; }   /* 0.1.1: raw frames as sent to the sink */
            frames++;
            Live[1]++;
            Live[2] += e.W[4];
            Live[3] = peak;
            Live[4] = n ? (ULONG)(sq / n) : 0;
            if (frames <= 4 || (frames % 50) == 0) { Put(0x80, e.W[4]); Put(0x81, peak); Put(0x82, Live[4]); }
        } else {
            Live[5]++;
            Put(0x85, e.W[0]);
            Put(0x86, e.W[4]);
        }
        if (!StopRequested) {
            tx = StreamQueue(tmpl, plen, i, stride, bytes, hslot, seq++);
            if (tx != 0) { Put(0x83, (ULONG)tx); ok = FALSE; }
        }
    }
    KeAcquireSpinLock(&Lock, &irql);
    StreamActive = 0;
    RxInfoCount = 0;   /* the cleanup's APR steps look their replies up from here */
    KeReleaseSpinLock(&Lock, irql);
    Put(0x87, frames);
    Put(0x88, ok);
    return ok;
}

static VOID SaveDump(VOID)
{
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\q2qmic\\Dump");
    UNICODE_STRING regs = RTL_CONSTANT_STRING(L"Regs");
    UNICODE_STRING live = RTL_CONSTANT_STRING(L"Live");
    UNICODE_STRING mmio = RTL_CONSTANT_STRING(L"Mmio");
    OBJECT_ATTRIBUTES oa;
    HANDLE key = NULL;
    ULONG disposition = 0;
    Live[9] = ExtraIntents;
    Live[10] = RxCount;
    InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwCreateKey(&key, KEY_SET_VALUE, &oa, 0, NULL, REG_OPTION_VOLATILE, &disposition))) {
        ZwSetValueKey(key, &regs, 0, REG_BINARY, Pairs, PairCount * 8);
        ZwSetValueKey(key, &live, 0, REG_BINARY, Live, sizeof(Live));
        ZwSetValueKey(key, &mmio, 0, REG_BINARY, MmioBlob, MmioUsed);
        ZwClose(key);
    }
}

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

static ULONG Session(VOID)
{
    PWSTR links = NULL;
    UNICODE_STRING link;
    PFILE_OBJECT file = NULL;
    PDEVICE_OBJECT dev = NULL;
    NTSTATUS status;
    LONG r;
    ULONG result = 1, i;

    status = IoGetDeviceInterfaces(&GUID_Q2Q_GLINK_CLASS, NULL, 0, &links);
    Put(0x10, (ULONG)status);
    if (!NT_SUCCESS(status) || !links || !links[0]) { if (links) ExFreePool(links); return 2; }
    RtlInitUnicodeString(&link, links);
    status = IoGetDeviceObjectPointer(&link, FILE_READ_DATA, &file, &dev);
    Put(0x12, (ULONG)status);
    ExFreePool(links);
    if (!NT_SUCCESS(status)) return 3;
    RtlZeroMemory(&If, sizeof(If));
    status = QueryGlinkInterface(dev, file);
    Put(0x13, (ULONG)status);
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
    Cfg.Priv = &Cfg;
    Cfg.Cb[0] = (PVOID)CbRx;          /* +0x28; +0x30/+0x38 NULL as the BSP client (q2qapr ap2) */
    Cfg.Cb[3] = (PVOID)CbTxDone;      /* +0x40 */
    Cfg.Cb[4] = (PVOID)CbState;       /* +0x48 */
    Cfg.Cb[5] = (PVOID)CbRxIntentReq; /* +0x50 */
    Cfg.Cb[6] = (PVOID)CbRxIntent;    /* +0x58 */
    Cfg.Cb[7] = (PVOID)CbSigs;        /* +0x60 */
    Cfg.Cb[8] = (PVOID)CbRxAbort;     /* +0x68 */
    Cfg.Cb[9] = (PVOID)CbTxAbort;     /* +0x70 */
    Handle = NULL;
    r = ((GLINK_OPEN)If.Fn[2])(&Cfg, &Handle);
    Put(0x20, (ULONG)r);
    if (r != 0 || !Handle) { CloseConfirmed = 1; KeMemoryBarrier(); result = 5; goto deref; }
    status = WaitMs(&EvConnected, 10000);
    Put(0x21, (ULONG)status);
    if (status != STATUS_SUCCESS) { result = 6; goto close; }
    for (i = 0; i < INTENT_COUNT; i++) {
        r = ((GLINK_QUEUE_RX_INTENT)If.Fn[6])(Handle, NULL, INTENT_SIZE);
        if (r != 0) { Put(0x22, (ULONG)r); break; }
    }
    Put(0x23, i);
    RtlCopyMemory(Script, SessionScript, sizeof(SessionScript));
    ScriptLen = sizeof(SessionScript);
    {
        ULONG f = RunScript();
        result = f ? 0x100 + f : 0;
    }
    SleepMs(100);
close:
    r = ((GLINK_CLOSE)If.Fn[3])(Handle);
    Put(0x50, (ULONG)r);
    if (r == 0) Put(0x51, (ULONG)WaitMs(&EvLocalDisc, 5000));
deref:
    Put(0x52, (ULONG)CloseConfirmed);
    ShmRelease(CloseConfirmed != 0);
    if (CloseConfirmed) {
        if (If.InterfaceDereference) If.InterfaceDereference(If.Context);
        ObDereferenceObject(file);
    }
    return result;
}

static VOID SessionMain(PVOID ctx)
{
    ULONG result;
    UNREFERENCED_PARAMETER(ctx);
    KeClearEvent(&EvConnected);
    KeClearEvent(&EvLocalDisc);
    KeClearEvent(&EvRx);
    KeClearEvent(&EvDone);
    PairCount = 0;
    RxCount = LastRxOpcode = LastState = StateReady = 0;
    TxNext = 0;
    CloseConfirmed = 0;
    ExtraIntents = 0;
    RxInfoCount = 0;
    MmioUsed = 0;
    TxBufNext = 0;
    RtlZeroMemory(Slot, sizeof(Slot));
    Shm = NULL; ShmSize = ShmMapped = ShmUnmapped = 0;
    Live[0]++;
    result = Session();
    Live[7] = result;
    Put(0x01, result);
    if (!CloseConfirmed) {
        Live[12] = 1;
        InterlockedExchange(&Poisoned, 1);
        if (DrvObj) DrvObj->DriverUnload = NULL;   /* a GLINK callback may still reach this image */
    }
    SavePcm();   /* 0.1.1: the first ~10 s of each session as copied to WaveRT (\SystemRoot\Temp\q2qapr-capture.pcm) */
    SaveDump();
    PsTerminateSystemThread(STATUS_SUCCESS);
}

/* ---- miniport side (PASSIVE_LEVEL) ---- */
void Q2qMicNote(ULONG id, ULONG value) { if (id == 0xA0) Live[13] = value; if (id == 0xA1) Live[14] = value; Put(id, value); }   /* 0.1.1: miniport-side records (0xA0+) */

void Q2qMicAprInit(PDRIVER_OBJECT drv)
{
    DrvObj = drv;
    KeInitializeSpinLock(&Lock);
    KeInitializeEvent(&EvConnected, NotificationEvent, FALSE);
    KeInitializeEvent(&EvLocalDisc, NotificationEvent, FALSE);
    KeInitializeEvent(&EvRx, NotificationEvent, FALSE);
    KeInitializeEvent(&EvDone, NotificationEvent, FALSE);
    ExInitializeFastMutex(&CtlMutex);
    SessionThread = NULL;
}

static BOOLEAN ReapThread(ULONG wait_ms)
{
    LARGE_INTEGER t;
    if (!SessionThread) return TRUE;
    t.QuadPart = -(LONGLONG)wait_ms * 10000;
    if (KeWaitForSingleObject(SessionThread, Executive, KernelMode, FALSE, &t) != STATUS_SUCCESS) return FALSE;
    ObDereferenceObject(SessionThread);
    SessionThread = NULL;
    return TRUE;
}

NTSTATUS Q2qMicSessionStart(void)
{
    HANDLE h;
    NTSTATUS st;
    ExAcquireFastMutex(&CtlMutex);
    if (SessionThread && !StopRequested) { ExReleaseFastMutex(&CtlMutex); return STATUS_SUCCESS; }   /* already running */
    if (!ReapThread(20000) || Poisoned) { ExReleaseFastMutex(&CtlMutex); return STATUS_DEVICE_BUSY; }
    InterlockedExchange(&StopRequested, 0);
    st = PsCreateSystemThread(&h, THREAD_ALL_ACCESS, NULL, NULL, NULL, SessionMain, NULL);
    if (NT_SUCCESS(st)) {
        st = ObReferenceObjectByHandle(h, SYNCHRONIZE, *PsThreadType, KernelMode, (PVOID *)&SessionThread, NULL);
        ZwClose(h);
        if (!NT_SUCCESS(st)) SessionThread = NULL;
    }
    ExReleaseFastMutex(&CtlMutex);
    return st;
}

void Q2qMicSessionStop(BOOLEAN wait)
{
    ExAcquireFastMutex(&CtlMutex);
    InterlockedExchange(&StopRequested, 1);
    KeSetEvent(&EvDone, IO_NO_INCREMENT, FALSE);
    if (wait) ReapThread(30000);
    ExReleaseFastMutex(&CtlMutex);
}
