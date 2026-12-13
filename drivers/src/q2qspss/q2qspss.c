// SPDX-License-Identifier: GPL-2.0-only
/*
 * q2qspss - GLINK SPSS edge for Windows on the Galaxy Z Fold3 (SM-F926B), 2026-12-09, fingerprint phase B.
 *
 * Reimplementation for Windows of the transport of Linux qcom_glink_spss.c + qcom_glink_native.c (GPL-2.0, Copyright (c)
 * The Linux Foundation; protocol as used by the Ubuntu port's kernel/drivers/qcom_glink_spss.c), of the spcom framing
 * (spcom.c, GPL-2.0: {u32 reserved, u32 txn_id} header, 'modified' messages carrying the physical address of a shared
 * buffer) and of the HLOS/SPSS shared heap of the Ubuntu port (qcom_sp_hlos_heap.c, GPL-2.0: contiguous memory assigned by
 * SCM to HLOS RW + CP_SPSS_HLOS_SHARED RW). Separate driver, GPL.
 *
 * The UEFI (Q2qSpssPilDxe, sp4 mode) boots the SPU (AOP load_state, PIL PAS 14) and only ALLOCATES SMEM item 478 for host 8;
 * it publishes the address in the volatile variable Q2qSpssProbe. This driver (legacy service; sp10: + one reported root device):
 *   - validates the address (inside SMEM 0x80900000..0x80B00000, size 4120) and maps the descriptor uncached;
 *   - sp6: allocates a contiguous pool below 4 GiB (16 MiB, else 8 MiB) for the buffers shared with the SPU and assigns it
 *     once by SCM MEM_ASSIGN (0x42000C16) from {HLOS} to {HLOS RW, CP_SPSS_HLOS_SHARED (0x24) RW}; it is never freed;
 *   - advertises the edge (0x1885008 = address, 0x1885010 = size), sends VERSION v1 (intent reuse) and rings IPCC 16:0;
 *   - runs the native GLINK protocol for Q2Q_RUN_SECONDS: VERSION_ACK, every remote OPEN gets OPEN_ACK plus our own OPEN
 *     (lcid = rcid) and two RX intents, RX_INTENT_REQ is granted, CLOSE is acknowledged, every received message is logged and
 *     released with RX_DONE_W_REUSE;
 *   - sp6: serves the secure-NVM protocol of the SPU on every channel named 'sec_nvm_*' (clean-room reimplementation of the
 *     behaviour of Android's sec_nvm daemon as documented in docs/fingerprint-feasibility.md, 2026-12-09 ): IsCommit,
 *     Create/Open partition (A/B segment files + the segments in shared memory), Commit, AsyncCommit, Abort, ScratchBuffer
 *     (database + per-app buffers) and InitDone. The NVM lives ONLY in this driver's own files under
 *     C:\ProgramData\Q2qSecNvm\ (starts empty); Android's spunvm/persist is never read or written. A request it cannot
 *     parse or does not know is logged and NOT answered (the SPU times out, as with Android's daemon);
 *   - sp7-sp9 loaded the SP apps over 'sp_kernel' (LOAD_APP answered -8); sp10 drops it: on LAHAINA the apps are part of
 *     spss1p and Android's spdaemon loads nothing (see the SPL section);
 *   - sp10: the SPL listener 0xB000 as a TrEE OS service device, with the SPSS -> APSS interrupt (IPCC 16:1) from qcipcc.
 * Log: \??\C:\data\q2qspss.log (one line per event). Writes: the two advertise registers, the TX FIFO and its head index,
 * the RX tail index (all inside SMEM 478), the IPCC send register, the shared pool, the files of C:\ProgramData\Q2qSecNvm and
 * (sp10) the 8-byte reply in QcTrEE's listener buffer.
 */
#include <ntddk.h>
#define NTSTRSAFE_LIB
#include <ntstrsafe.h>

// ntifs.h declarations (exported by ntoskrnl), not in ntddk.h
NTSYSAPI NTSTATUS NTAPI ZwFlushBuffersFile(HANDLE FileHandle, PIO_STATUS_BLOCK IoStatusBlock);
NTSYSAPI NTSTATUS NTAPI ZwDeleteFile(POBJECT_ATTRIBUTES ObjectAttributes);

#define Q2Q_RUN_SECONDS     0       // sp13: 0 = until the reboot (PnP root device started at every boot)
#define SMEM_LO             0x80900000ULL
#define SMEM_HI             0x80B00000ULL
#define FIFO                2048
#define CFG_SIZE            24
#define EDGE_SIZE           (CFG_SIZE + 2 * FIFO)
#define ADV_PAGE            0x1885000ULL
#define IPCC_PAGE           0x408000ULL
#define IPCC_SEND_OFF       0x0C
#define IPCC_SPSS0          ((16U << 16) | 0)
#define MAX_CH              16
#define NAME_MAX            32
#define MAX_RINT            4
#define REQ_MAX             512
#define TAG                 'ssqQ'

enum { CMD_VERSION = 0, CMD_VERSION_ACK = 1, CMD_OPEN = 2, CMD_CLOSE = 3, CMD_OPEN_ACK = 4, CMD_INTENT = 5, CMD_RX_DONE = 6,
       CMD_RX_INTENT_REQ = 7, CMD_RX_INTENT_REQ_ACK = 8, CMD_TX_DATA = 9, CMD_CLOSE_ACK = 11, CMD_TX_DATA_CONT = 12,
       CMD_READ_NOTIF = 13, CMD_RX_DONE_W_REUSE = 14, CMD_SIGNALS = 15 };

typedef struct {
    ULONG TxTail, TxHead, TxFifoSize, RxTail, RxHead, RxFifoSize;
} EDGE_CFG;

typedef struct { ULONG Iid, Size; BOOLEAN Valid, Free; } RINTENT;

typedef struct {
    BOOLEAN Used;
    char    Name[NAME_MAX];
    ULONG   Msgs, Bytes, Acked;
    RINTENT RInt[MAX_RINT];      // remote RX intents we may use for TX
    UCHAR   Pend[8 + 64];        // one spcom reply waiting for a remote intent
    ULONG   PendLen;
} CHANNEL;

static volatile UCHAR *Edge;        // descriptor + TX FIFO + RX FIFO
static volatile UCHAR *Adv;         // page of 0x1885000
static volatile UCHAR *Ipcc;        // page of 0x408000
static HANDLE          LogFile;
static HANDLE          Thread;
static KEVENT          StopEvent;
static CHANNEL         Ch[MAX_CH];
static ULONG           NextIid = 0x100;
static ULONG64         EdgePa;
static UCHAR           probe[1024];   // static, not on the stack (/GS cookie helpers are not linked)

static GUID ProbeGuid = { 0x4f14baf0, 0x498d, 0x4295, { 0xa2, 0x6e, 0x76, 0x9b, 0x8c, 0xab, 0xe7, 0xf0 } };

#ifndef Q2Q_HOST_TEST
static KMUTEX LogLock;      // sp10: the pump and the SPL listener IRPs log from different threads (PASSIVE_LEVEL both)
#endif

static void Log(const char *fmt, ...)
{
    static char line[512];   // static, serialized by LogLock; no /GS stack arrays
    va_list ap;
    size_t n = 0;
    IO_STATUS_BLOCK io;
    LARGE_INTEGER end;
    if (!LogFile) return;
#ifndef Q2Q_HOST_TEST
    if (KeAreAllApcsDisabled()) return;
    KeWaitForSingleObject(&LogLock, Executive, KernelMode, FALSE, NULL);
#endif
    va_start(ap, fmt);
    RtlStringCbVPrintfA(line, sizeof(line) - 2, fmt, ap);
    va_end(ap);
    RtlStringCbLengthA(line, sizeof(line) - 2, &n);
    line[n++] = '\r'; line[n++] = '\n';
    end.HighPart = -1; end.LowPart = FILE_WRITE_TO_END_OF_FILE;
    ZwWriteFile(LogFile, NULL, NULL, NULL, &io, line, (ULONG)n, &end, NULL);
    // the log is opened FILE_WRITE_THROUGH: every line reaches the disk
#ifndef Q2Q_HOST_TEST
    KeReleaseMutex(&LogLock, FALSE);
#endif
}

static const char *Hex(const UCHAR *d, ULONG n)
{
    static char hex[2 * 160 + 4];
    ULONG i;
    if (n > 160) n = 160;
    for (i = 0; i < n; i++) RtlStringCbPrintfA(hex + 2 * i, sizeof(hex) - 2 * i, "%02x", d[i]);
    hex[2 * n] = 0;
    return hex;
}

#ifndef Q2Q_HOST_TEST
static void ArmSpssOnce(void);
static void PublishNvmReady(void);
#endif

#ifndef Q2Q_HOST_TEST   // host test (build/q2q-secnvm-re-20261209/hosttest): only the pool allocator and the sec_nvm server
/* =============================== GLINK =============================== */

static EDGE_CFG *Cfg(void) { return (EDGE_CFG *)Edge; }
static volatile UCHAR *TxFifo(void) { return Edge + CFG_SIZE; }
static volatile UCHAR *RxFifo(void) { return Edge + CFG_SIZE + FIFO; }
static ULONG RdU32(volatile ULONG *p) { return READ_REGISTER_ULONG((volatile ULONG *)p); }
static void WrU32(volatile ULONG *p, ULONG v) { WRITE_REGISTER_ULONG((volatile ULONG *)p, v); }

static void Kick(void) { KeMemoryBarrier(); WRITE_REGISTER_ULONG((volatile ULONG *)(Ipcc + IPCC_SEND_OFF), IPCC_SPSS0); }

static ULONG TxAvail(void)
{
    ULONG head = RdU32(&Cfg()->TxHead), tail = RdU32(&Cfg()->TxTail);
    ULONG avail = (tail <= head) ? FIFO - head + tail : tail - head;
    return avail < 16 ? 0 : avail - 16;          // FIFO_FULL_RESERVE + TX_BLOCKED_CMD_RESERVE
}

// glink_spss_tx_write(): header then data, head aligned to 8; waits (bounded) for room. FALSE if the FIFO stays full.
static BOOLEAN TxWrite(const void *hdr, ULONG hlen, const void *data, ULONG dlen)
{
    ULONG head, i, tries;
    const UCHAR *h = (const UCHAR *)hdr, *d = (const UCHAR *)data;
    for (tries = 0; TxAvail() < ((hlen + dlen + 7) & ~7U); tries++) {
        LARGE_INTEGER t; t.QuadPart = -10000;    // 1 ms
        if (tries > 200) { Log("tx: FIFO full (need %lu, avail %lu)", hlen + dlen, TxAvail()); return FALSE; }
        KeDelayExecutionThread(KernelMode, FALSE, &t);
    }
    head = RdU32(&Cfg()->TxHead);
    for (i = 0; i < hlen; i++) { TxFifo()[head] = h[i]; if (++head == FIFO) head = 0; }
    for (i = 0; i < dlen; i++) { TxFifo()[head] = d[i]; if (++head == FIFO) head = 0; }
    head = (head + 7) & ~7U;
    if (head >= FIFO) head -= FIFO;
    KeMemoryBarrier();
    WrU32(&Cfg()->TxHead, head);
    return TRUE;
}

static void SendCmd(USHORT cmd, USHORT p1, ULONG p2)
{
    ULONG m[2];
    m[0] = cmd | ((ULONG)p1 << 16);
    m[1] = p2;
    TxWrite(m, sizeof(m), NULL, 0);
}

static void RxPeek(ULONG tail, ULONG off, void *out, ULONG count)
{
    UCHAR *o = (UCHAR *)out;
    ULONG i, p = tail + off;
    while (p >= FIFO) p -= FIFO;
    for (i = 0; i < count; i++) { o[i] = RxFifo()[p]; if (++p == FIFO) p = 0; }
}

static const char *ChName(ULONG cid) { return (cid < MAX_CH && Ch[cid].Used) ? Ch[cid].Name : "?"; }

static void SendIntents(ULONG lcid, ULONG count, ULONG size)
{
    static ULONG m[2 + 2 * 4];
    ULONG i;
    if (count > 4) count = 4;
    m[0] = CMD_INTENT | (lcid << 16);
    m[1] = count;
    for (i = 0; i < count; i++) { m[2 + 2 * i] = size; m[3 + 2 * i] = NextIid++; }
    TxWrite(m, 8 + 8 * count, NULL, 0);
}

// TX_DATA of one message on channel lcid, into a free remote intent large enough. FALSE (nothing sent) if there is none.
static BOOLEAN SendData(ULONG lcid, const void *payload, ULONG plen)
{
    static ULONG m[4];
    ULONG i;
    if (lcid >= MAX_CH) return FALSE;
    for (i = 0; i < MAX_RINT; i++)
        if (Ch[lcid].RInt[i].Valid && Ch[lcid].RInt[i].Free && Ch[lcid].RInt[i].Size >= plen) break;
    if (i == MAX_RINT) return FALSE;
    m[0] = CMD_TX_DATA | (lcid << 16);
    m[1] = Ch[lcid].RInt[i].Iid;
    m[2] = plen;            // chunk_size
    m[3] = 0;               // left_size
    if (!TxWrite(m, sizeof(m), payload, plen)) return FALSE;
    Ch[lcid].RInt[i].Free = FALSE;      // in use until RX_DONE (gone) or RX_DONE_W_REUSE (free again)
    return TRUE;
}

// A spcom reply: sent now if the SPU has a free intent, else kept (one per channel) and an intent is requested.
static void Reply(ULONG lcid, const UCHAR *msg, ULONG len)
{
    if (SendData(lcid, msg, len)) {
        Kick();
        Log("tx '%s' %lu B %s", ChName(lcid), len, Hex(msg, len));
        return;
    }
    if (len > sizeof(Ch[lcid].Pend)) { Log("tx '%s': reply of %lu B too large, dropped", ChName(lcid), len); return; }
    if (Ch[lcid].PendLen) Log("tx '%s': previous pending reply replaced", ChName(lcid));
    RtlCopyMemory(Ch[lcid].Pend, msg, len);
    Ch[lcid].PendLen = len;
    SendCmd(CMD_RX_INTENT_REQ, (USHORT)lcid, len);
    Kick();
    Log("tx '%s': no free remote intent, reply of %lu B pending, RX_INTENT_REQ sent", ChName(lcid), len);
}

static void FlushPending(ULONG lcid)
{
    if (lcid >= MAX_CH || !Ch[lcid].PendLen) return;
    if (SendData(lcid, Ch[lcid].Pend, Ch[lcid].PendLen)) {
        Kick();
        Log("tx '%s' (pending) %lu B %s", ChName(lcid), Ch[lcid].PendLen, Hex(Ch[lcid].Pend, Ch[lcid].PendLen));
        Ch[lcid].PendLen = 0;
    }
}

#endif  // Q2Q_HOST_TEST
/* ============================ shared pool ============================ */

#define POOL_MAX            (16U << 20)
#define POOL_MIN            (8U << 20)
#define SCM_MEM_ASSIGN      0x42000C16ULL  /* SIP, SMC64, service 0x0C (MP), command 0x16 */
#define SCM_ARGINFO         0x1117ULL      /* 7 args: RO, VAL, RO, VAL, RO, VAL, VAL */
#define VMID_HLOS           3UL
#define VMID_CP_SPSS_HLOS_SHARED 0x24UL
#define PERM_RW             6UL
#define SCM_EBUSY           ((UINT64)(INT64)-12)

extern void Q2qSmc(UINT64 *regs);
static UINT64  SmcRegs[8];
static UCHAR  *PoolVa;
static ULONG64 PoolPa;
static ULONG   PoolPages;
static BOOLEAN PoolShared;          // the SCM assignment succeeded: only then the SPU gets addresses inside the pool
static UCHAR   PoolUsed[POOL_MAX / PAGE_SIZE];

typedef struct _VM_PERM { UINT32 Vmid, Perm; UINT64 Ctx; UINT32 CtxSize, Unused; } VM_PERM;   // 24 bytes (q2qrmtassign mdm5)
C_ASSERT(sizeof(VM_PERM) == 24);
typedef struct _MEM_INFO { UINT64 Base, Size; } MEM_INFO;

#ifndef Q2Q_HOST_TEST
/* SCM MEM_ASSIGN of [base, base + size) from {HLOS} to the nDst VMIDs of dstVmid (RW each); returns ret0 (0 = done).
 * Arguments in one non-cached page below 4 GiB (format of q2qrmtassign); busy (-12) retried up to 50 times, 20 ms apart. */
static UINT64 ScmAssign(UINT64 base, UINT64 size, const UINT32 *dstVmid, ULONG nDst, ULONG *busyOut)
{
    PHYSICAL_ADDRESS lo, hi, bd, pa;
    KAFFINITY prev;
    UCHAR *page;
    UINT32 *src;
    VM_PERM *dst;
    MEM_INFO *info;
    UINT64 *extra;
    ULONG i, busy = 0;
    lo.QuadPart = 0; hi.QuadPart = 0xFFFFFFFFLL; bd.QuadPart = 0;
    page = (UCHAR *)MmAllocateContiguousMemorySpecifyCache(PAGE_SIZE, lo, hi, bd, MmNonCached);
    if (!page) return (UINT64)-1;
    RtlZeroMemory(page, PAGE_SIZE);
    pa = MmGetPhysicalAddress(page);
    src = (UINT32 *)page;
    dst = (VM_PERM *)(page + 0x40);
    info = (MEM_INFO *)(page + 0x80);
    extra = (UINT64 *)(page + 0xC0);
    src[0] = VMID_HLOS;
    for (i = 0; i < nDst && i < 2; i++) { dst[i].Vmid = dstVmid[i]; dst[i].Perm = PERM_RW; }
    info->Base = base; info->Size = size;
    extra[0] = sizeof(UINT32);
    extra[1] = (UINT64)pa.QuadPart + 0x40;
    extra[2] = (UINT64)i * sizeof(VM_PERM);
    extra[3] = 0;
    KeMemoryBarrier();
    prev = KeSetSystemAffinityThreadEx((KAFFINITY)1);
    for (;;) {
        RtlZeroMemory(SmcRegs, sizeof(SmcRegs));
        SmcRegs[0] = SCM_MEM_ASSIGN;
        SmcRegs[1] = SCM_ARGINFO;
        SmcRegs[2] = (UINT64)pa.QuadPart + 0x80;
        SmcRegs[3] = sizeof(MEM_INFO);
        SmcRegs[4] = (UINT64)pa.QuadPart;
        SmcRegs[5] = (UINT64)pa.QuadPart + 0xC0;
        Q2qSmc(SmcRegs);
        if (SmcRegs[0] != SCM_EBUSY || busy >= 50) break;
        busy++;
        {
            LARGE_INTEGER d; d.QuadPart = -10LL * 1000 * 20;
            KeDelayExecutionThread(KernelMode, FALSE, &d);
        }
    }
    KeRevertToUserAffinityThreadEx(prev);
    MmFreeContiguousMemorySpecifyCache(page, PAGE_SIZE, MmNonCached);
    if (busyOut) *busyOut = busy;
    return SmcRegs[0];
}

static void PoolInit(void)
{
    PHYSICAL_ADDRESS lo, hi, bd;
    ULONG size, busy = 0;
    UINT32 dst[2] = { VMID_HLOS, VMID_CP_SPSS_HLOS_SHARED };
    UINT64 r;
    lo.QuadPart = 0; hi.QuadPart = 0xFFFFFFFFLL; bd.QuadPart = 0;
    for (size = POOL_MAX; size >= POOL_MIN; size /= 2) {
        PoolVa = (UCHAR *)MmAllocateContiguousMemorySpecifyCache(size, lo, hi, bd, MmNonCached);
        if (PoolVa) break;
    }
    if (!PoolVa) { Log("pool: no contiguous memory below 4 GiB (8-16 MiB): no shared buffers"); return; }
    RtlZeroMemory(PoolVa, size);
    PoolPa = (ULONG64)MmGetPhysicalAddress(PoolVa).QuadPart;
    PoolPages = size / PAGE_SIZE;
    Log("pool: %lu KiB at pa 0x%llx (non-cached)", size >> 10, PoolPa);
    r = ScmAssign(PoolPa, size, dst, 2, &busy);
    Log("pool: SCM MEM_ASSIGN {HLOS} -> {HLOS RW, CP_SPSS_HLOS_SHARED 0x24 RW}: ret0 0x%llx ret1 0x%llx busy %lu", r, SmcRegs[1], busy);
    PoolShared = r == 0;
    if (!PoolShared) Log("pool: NOT shared with the SPU: no buffer address will be handed out (requests get 'no memory')");
}

/* sp11 (2026-12-10): the 20 KiB control buffer keymaster64 binds with its command 0x20d (Ubuntu port: a buffer of the
 * qcom,secure-sp-tz carveout, assigned from HLOS to CP_SPSS_SP_SHARED 0x22 only, kept until the reboot; on LAHAINA Android takes
 * it from ION heap 13 = sp_region HYP_CMA). Here: 20 KiB of physically contiguous pages below 4 GiB obtained WITHOUT a kernel
 * mapping (MmAllocatePagesForMdlEx, non-cached, zeroed), assigned by SCM from {HLOS} to {CP_SPSS_SP_SHARED RW}; HLOS never
 * touches them again and never frees them. The physical address goes to Services\Q2qSpss\Parameters\KmDmaPa (REG_QWORD) for
 * q2q_fptest kminit, which puts it in the 0x20d request {u32 0x20d, u64 pa, u32 20480} (offset 4, as the stock send). */
#define KMDMA_SIZE          0x5000
#define VMID_CP_SPSS_SP_SHARED 0x22UL
static ULONG64 KmDmaPa;

static void KmDmaInit(PUNICODE_STRING regPath)
{
    PHYSICAL_ADDRESS lo, hi, sk;
    PMDL mdl;
    PPFN_NUMBER pfn;
    ULONG i, n, busy = 0;
    UINT32 dst[1] = { VMID_CP_SPSS_SP_SHARED };
    UINT64 r;
    lo.QuadPart = 0; hi.QuadPart = 0xFFFFFFFFLL; sk.QuadPart = 0;
    mdl = MmAllocatePagesForMdlEx(lo, hi, sk, KMDMA_SIZE, MmNonCached, MM_ALLOCATE_REQUIRE_CONTIGUOUS_CHUNKS | MM_ALLOCATE_FULLY_REQUIRED);
    if (!mdl) { Log("kmdma: no contiguous 20 KiB below 4 GiB"); return; }
    n = (ULONG)(MmGetMdlByteCount(mdl) / PAGE_SIZE);
    pfn = MmGetMdlPfnArray(mdl);
    for (i = 1; i < n; i++) if (pfn[i] != pfn[0] + i) break;
    if (n != KMDMA_SIZE / PAGE_SIZE || i != n) { Log("kmdma: pages not contiguous (%lu of %lu): not used, kept", i, n); return; }
    r = ScmAssign((UINT64)pfn[0] << PAGE_SHIFT, KMDMA_SIZE, dst, 1, &busy);
    Log("kmdma: 20 KiB at pa 0x%llx (no mapping): SCM MEM_ASSIGN {HLOS} -> {CP_SPSS_SP_SHARED 0x22 RW} ret0 0x%llx busy %lu",
        (UINT64)pfn[0] << PAGE_SHIFT, r, busy);
    if (r != 0) return;          // the pages are never freed either way
    KmDmaPa = (ULONG64)pfn[0] << PAGE_SHIFT;
    {
        static WCHAR keyPath[300];
        UNICODE_STRING k, v;
        OBJECT_ATTRIBUTES oa;
        HANDLE h;
        NTSTATUS st = STATUS_INVALID_PARAMETER;
        if (regPath && NT_SUCCESS(RtlStringCbPrintfW(keyPath, sizeof(keyPath), L"%wZ\\Parameters", regPath))) {
            RtlInitUnicodeString(&k, keyPath);
            InitializeObjectAttributes(&oa, &k, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
            st = ZwCreateKey(&h, KEY_SET_VALUE, &oa, 0, NULL, REG_OPTION_VOLATILE, NULL);
            if (NT_SUCCESS(st)) {
                RtlInitUnicodeString(&v, L"KmDmaPa");
                st = ZwSetValueKey(h, &v, 0, REG_QWORD, &KmDmaPa, sizeof(KmDmaPa));
                ZwClose(h);
            }
        }
        Log("kmdma: KmDmaPa published 0x%08lx", st);
    }
}
#endif  // Q2Q_HOST_TEST

// Page-granular first fit inside the pool; the memory is zeroed. NULL if there is no room.
static UCHAR *PoolAlloc(ULONG bytes, ULONG64 *pa)
{
    ULONG need = (bytes + PAGE_SIZE - 1) / PAGE_SIZE, i, j, run = 0;
    if (!PoolVa || !PoolShared || !need) return NULL;
    for (i = 0; i < PoolPages; i++) {
        run = PoolUsed[i] ? 0 : run + 1;
        if (run == need) {
            ULONG s = i + 1 - need;
            for (j = s; j <= i; j++) PoolUsed[j] = 1;
            RtlZeroMemory(PoolVa + (SIZE_T)s * PAGE_SIZE, (SIZE_T)need * PAGE_SIZE);
            *pa = PoolPa + (ULONG64)s * PAGE_SIZE;
            return PoolVa + (SIZE_T)s * PAGE_SIZE;
        }
    }
    return NULL;
}

static void PoolFree(UCHAR *va, ULONG bytes)
{
    ULONG s, n, j;
    if (!va || !PoolVa) return;
    s = (ULONG)((va - PoolVa) / PAGE_SIZE);
    n = (bytes + PAGE_SIZE - 1) / PAGE_SIZE;
    for (j = s; j < s + n && j < PoolPages; j++) PoolUsed[j] = 0;
}

/* ============================ NVM files ============================ */

#ifndef SN_DIR
#define SN_DIR      L"\\??\\C:\\ProgramData\\Q2qSecNvm"
#endif
#define BOUNCE      65536
#define E_NOENT     (-2)
#define E_NOMEM     (-12)
#define E_BUSY      (-16)
#define E_EXIST     (-17)
#define E_INVAL     (-22)
#define E_BADMSG    (-74)
#define E_NOBUFS    (-105)
#define E_IO        (-5)

static UCHAR *Bounce;

static NTSTATUS FOpen(PCWSTR path, BOOLEAN create, HANDLE *h)
{
    UNICODE_STRING u;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK io;
    RtlInitUnicodeString(&u, path);
    InitializeObjectAttributes(&oa, &u, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    return ZwCreateFile(h, GENERIC_READ | GENERIC_WRITE | SYNCHRONIZE, &oa, &io, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ,
                        create ? FILE_OVERWRITE_IF : FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
}

static int ErrOf(NTSTATUS st)
{
    if (st == STATUS_OBJECT_NAME_NOT_FOUND || st == STATUS_OBJECT_PATH_NOT_FOUND || st == STATUS_NO_SUCH_FILE) return E_NOENT;
    return E_IO;
}

// pread/pwrite of len bytes at off through the cached bounce buffer (the shared pool is mapped non-cached). FALSE if short.
static BOOLEAN FRw(HANDLE h, ULONG off, UCHAR *buf, ULONG len, BOOLEAN write)
{
    ULONG done = 0;
    while (done < len) {
        ULONG n = len - done > BOUNCE ? BOUNCE : len - done;
        IO_STATUS_BLOCK io;
        LARGE_INTEGER at;
        NTSTATUS st;
        at.QuadPart = (LONGLONG)off + done;
        if (write) {
            RtlCopyMemory(Bounce, buf + done, n);
            st = ZwWriteFile(h, NULL, NULL, NULL, &io, Bounce, n, &at, NULL);
        } else {
            st = ZwReadFile(h, NULL, NULL, NULL, &io, Bounce, n, &at, NULL);
            if (NT_SUCCESS(st) && io.Information == n) RtlCopyMemory(buf + done, Bounce, n);
        }
        if (!NT_SUCCESS(st) || io.Information != n) {
            Log("  file %s of %lu B at %lu failed: 0x%08lx (%Iu)", write ? "write" : "read", n, off + done, st, io.Information);
            return FALSE;
        }
        done += n;
    }
    return TRUE;
}

static void FSync(HANDLE h) { IO_STATUS_BLOCK io; (void)ZwFlushBuffersFile(h, &io); }

static void FDelete(PCWSTR path)
{
    UNICODE_STRING u;
    OBJECT_ATTRIBUTES oa;
    RtlInitUnicodeString(&u, path);
    InitializeObjectAttributes(&oa, &u, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (NT_SUCCESS(ZwDeleteFile(&oa))) Log("  removed deprecated file %ws", path);
}

static BOOLEAN FExists(PCWSTR path)
{
    HANDLE h;
    UNICODE_STRING u;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK io;
    RtlInitUnicodeString(&u, path);
    InitializeObjectAttributes(&oa, &u, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwCreateFile(&h, FILE_READ_ATTRIBUTES | SYNCHRONIZE, &oa, &io, NULL, 0, FILE_SHARE_READ | FILE_SHARE_WRITE,
                                 FILE_OPEN, FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0))) return FALSE;
    ZwClose(h);
    return TRUE;
}

static void MakeDir(void)
{
    HANDLE h;
    UNICODE_STRING u;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK io;
    NTSTATUS st;
    RtlInitUnicodeString(&u, SN_DIR);
    InitializeObjectAttributes(&oa, &u, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwCreateFile(&h, FILE_LIST_DIRECTORY | SYNCHRONIZE, &oa, &io, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ | FILE_SHARE_WRITE,
                      FILE_OPEN_IF, FILE_DIRECTORY_FILE | FILE_SYNCHRONOUS_IO_NONALERT, NULL, 0);
    Log("nvm dir %ws: 0x%08lx (%s)", SN_DIR, st, io.Information == FILE_CREATED ? "created" : "existing");
    if (NT_SUCCESS(st)) ZwClose(h);
}

/* ============================ secure NVM ============================ */
/*
 * Segment of N blocks of 1 KiB, same layout in the file and in the shared buffer (Android sec_nvm, NvmSegment):
 *   [0, D)                data, D = N * 1024
 *   [D, D + L)            per-block hashes (48 B each), L = (N >> 5) * 1536
 *   [D + L, + L1Len)      L1 + root hash block, L1Len = (N & ~31) + 0x40; marker inside it (SKP: 32 B at +(N & ~31) + 0x10,
 *                         ARI: 16 B at +(N & ~31) + 0x30)
 *   T = D + L + (N & ~31) + 0x43 + N
 *   file:   bytemap (N B) at T - 3 - N, transaction counter (u32) at T - 3 (file of T + 1 bytes)
 *   shared: the SPU's bytemap (N B) at T - 1 - N, async-commit-done flag at T - 1; the segment takes round_up(align8(T), 4 KiB)
 */
#define SN_MAXSEG   5
#define SN_MAXN     8192

typedef struct {
    ULONG  N, D, L, T, Size;
    ULONG  L1Off, L1Len, MarkerOff, MarkerLen, FileBm, DdrBm, CntOff;
    ULONG  Counter, BufOff;
    UCHAR *Bm;                      // our copy of the bytemap of the last commit (N bytes)
    WCHAR  Path[2][192];
} SN_SEG;

typedef struct {
    BOOLEAN HasUuid;
    UCHAR   Uuid[16];
    WCHAR   UuidHex[40];
    ULONG   NSeg;
    SN_SEG  Seg[SN_MAXSEG];
    UCHAR  *Buf;
    ULONG64 BufPa;
    ULONG   BufSize;
    BOOLEAN AsyncHave;              // a finished async commit whose 0x12-byte response IsCommit has not delivered yet
    UCHAR   AsyncRsp[0x12];
} SN_MGR;

static SN_MGR  Mgr[MAX_CH];
static ULONG   SnState;             // Android's m_state: 0 init, 1 SKP created, 2 SKP opened, 3 SKP created+committed, 4 NVM ready
static UCHAR  *Sbdb;                // scratch database (4 KiB shared)
static ULONG64 SbdbPa;
static UCHAR  *SbBuf[3];            // per-app scratch buffers
static ULONG64 SbPa[3];
static UCHAR   Rsp[8 + 64];
static UCHAR   Marker[64];

static BOOLEAN SegGeom(SN_SEG *s, ULONG n, BOOLEAN skp)
{
    ULONG64 t;
    if (n == 0 || n > SN_MAXN) return FALSE;
    s->N = n;
    s->D = n * 1024;
    s->L = (n >> 5) * 1536;
    t = (ULONG64)s->D + s->L + ((n & ~31U) + 0x30) + 0x10;
    t |= 2;
    t += (ULONG64)n + 1;
    s->T = (ULONG)t;
    s->Size = (ULONG)((((t + 7) & ~7ULL) + PAGE_SIZE - 1) & ~(ULONG64)(PAGE_SIZE - 1));
    s->L1Off = s->D + s->L;
    s->L1Len = (n & ~31U) + 0x40;
    s->MarkerOff = s->D + s->L + (n & ~31U) + (skp ? 0x10 : 0x30);
    s->MarkerLen = skp ? 0x20 : 0x10;
    s->CntOff = s->T - 3;
    s->FileBm = s->T - 3 - n;
    s->DdrBm = s->T - 1 - n;
    if ((ULONG64)s->D + 48ULL * n > s->Size) return FALSE;    // hash reads of the last blocks must stay inside the segment
    return TRUE;
}

static UCHAR *SegVa(SN_MGR *m, SN_SEG *s) { return m->Buf + s->BufOff; }

static void MgrReset(SN_MGR *m)
{
    ULONG i;
    for (i = 0; i < SN_MAXSEG; i++) {
        if (m->Seg[i].Bm) ExFreePoolWithTag(m->Seg[i].Bm, TAG);
        RtlZeroMemory(&m->Seg[i], sizeof(m->Seg[i]));
    }
    m->NSeg = 0;
    if (m->Buf) PoolFree(m->Buf, m->BufSize);
    m->Buf = NULL; m->BufPa = 0; m->BufSize = 0;
}

static void ClearUuid(SN_MGR *m) { m->HasUuid = FALSE; RtlZeroMemory(m->Uuid, sizeof(m->Uuid)); m->UuidHex[0] = 0; }

// Android: a channel keeps the first UUID it was given; another one is a 'UUID redefinition' (-EINVAL).
static BOOLEAN SetUuid(SN_MGR *m, const UCHAR *u)
{
    ULONG i;
    if (m->HasUuid) return RtlCompareMemory(m->Uuid, u, 16) == 16;
    RtlCopyMemory(m->Uuid, u, 16);
    for (i = 0; i < 16; i++) RtlStringCbPrintfW(m->UuidHex + 2 * i, sizeof(m->UuidHex) - 4 * i, L"%02x", u[i]);
    m->HasUuid = TRUE;
    return TRUE;
}

static void SegPaths(SN_MGR *m, SN_SEG *s, ULONG idx)
{
    RtlStringCbPrintfW(s->Path[0], sizeof(s->Path[0]), L"%s\\%s_%lu_0", SN_DIR, m->UuidHex, idx);
    RtlStringCbPrintfW(s->Path[1], sizeof(s->Path[1]), L"%s\\%s_%lu_1", SN_DIR, m->UuidHex, idx);
}

static ULONG GetCounter(SN_SEG *s, HANDLE h)
{
    static ULONG c;
    c = 0;
    if (!FRw(h, s->CntOff, (UCHAR *)&c, 4, FALSE)) { Log("  failed to read transaction counter"); return 0; }
    return c;
}

static BOOLEAN SetCounter(SN_SEG *s, HANDLE h, ULONG v)
{
    static ULONG c;
    c = v;
    if (!FRw(h, s->CntOff, (UCHAR *)&c, 4, TRUE)) return FALSE;
    FSync(h);
    return TRUE;
}

static BOOLEAN MatchMarker(SN_SEG *s, HANDLE h, const UCHAR *marker)
{
    if (!FRw(h, s->MarkerOff, Marker, s->MarkerLen, FALSE)) { Log("  failed to read marker"); return FALSE; }
    return RtlCompareMemory(Marker, marker, s->MarkerLen) == s->MarkerLen;
}

// createSegmentFile(): new (truncated) file holding only the marker and the transaction counter.
static int CreateSegFile(SN_SEG *s, ULONG c, ULONG counter, const UCHAR *marker)
{
    HANDLE h;
    NTSTATUS st = FOpen(s->Path[c], TRUE, &h);
    int ret = 0;
    if (!NT_SUCCESS(st)) { Log("  failed to create %ws: 0x%08lx", s->Path[c], st); return E_IO; }
    RtlCopyMemory(Marker, marker, s->MarkerLen);
    if (!FRw(h, s->MarkerOff, Marker, s->MarkerLen, TRUE) || !SetCounter(s, h, counter)) ret = E_IO;
    ZwClose(h);
    return ret;
}

// open_files(): both copies must exist; the active one carries the request's marker (both: the larger counter).
static int OpenFiles(SN_SEG *s, const UCHAR *marker, HANDLE *active, HANDLE *other, ULONG *activeIdx)
{
    HANDLE h0 = NULL, h1 = NULL;
    NTSTATUS st;
    BOOLEAN m0, m1;
    ULONG a;
    *active = *other = NULL;
    st = FOpen(s->Path[0], FALSE, &h0);
    if (!NT_SUCCESS(st)) { Log("  can't open %ws: 0x%08lx", s->Path[0], st); return ErrOf(st); }
    st = FOpen(s->Path[1], FALSE, &h1);
    if (!NT_SUCCESS(st)) { Log("  can't open %ws: 0x%08lx", s->Path[1], st); ZwClose(h0); return ErrOf(st); }
    m0 = MatchMarker(s, h0, marker);
    m1 = MatchMarker(s, h1, marker);
    if (m0 && m1) {
        ULONG c0 = GetCounter(s, h0), c1 = GetCounter(s, h1);
        Log("  both markers match (ari bypass): counters %lu / %lu", c0, c1);
        if (!c0 && !c1) { ZwClose(h0); ZwClose(h1); return E_BADMSG; }
        a = (c0 >= c1) ? 0 : 1;
    } else if (m0) {
        a = 0;
    } else if (m1) {
        a = 1;
    } else {
        Log("  both markers mismatch; request marker %s", Hex(marker, s->MarkerLen));
        ZwClose(h0); ZwClose(h1);
        return E_BADMSG;
    }
    *active = a ? h1 : h0;
    *other = a ? h0 : h1;
    *activeIdx = a;
    return 0;
}

// load_seg_from_file(): blocks flagged in bm (cleared as they are loaded) + their hashes, L1/root, our bytemap, counter.
static int LoadSeg(SN_MGR *m, SN_SEG *s, HANDLE h, UCHAR *bm)
{
    UCHAR *va = SegVa(m, s);
    ULONG b = 0, c;
    while (b < s->N) {
        if (!bm[b]) { b++; continue; }
        for (c = 0; b + c < s->N && bm[b + c]; c++) {}
        if (!FRw(h, b * 1024, va + b * 1024, c * 1024, FALSE)) return E_IO;
        if (!FRw(h, s->D + 48 * b, va + s->D + 48 * b, 48 * c, FALSE)) return E_IO;
        RtlZeroMemory(bm + b, c);
        b += c;
    }
    if (!FRw(h, s->L1Off, va + s->L1Off, s->L1Len, FALSE)) { Log("  failed to read L1+root hash block"); return E_IO; }
    if (!FRw(h, s->FileBm, s->Bm, s->N, FALSE)) { Log("  failed to read bytemap block"); return E_IO; }
    s->Counter = GetCounter(s, h);
    if (!s->Counter) Log("  file counter is undefined");
    return 0;
}

// Segment entry of a Commit/Abort request: {u8 index, u8 CMAC[16]} at 0x12 + 17 i; the SKP commit marker (ARC) is at 0x67.
static const UCHAR *EntryMarker(const UCHAR *q, ULONG i, BOOLEAN skp) { return skp ? q + 0x67 : q + 0x13 + 17 * i; }

static int CommitSeg(SN_MGR *m, SN_SEG *s, const UCHAR *marker)
{
    HANDLE a, o;
    ULONG ai, co, b, c;
    UCHAR *va = SegVa(m, s);
    int ret = OpenFiles(s, marker, &a, &o, &ai);
    if (ret) return ret;
    co = GetCounter(s, o);
    if (co && co < s->Counter) {
        for (b = 0; b < s->N; b++) s->Bm[b] |= va[s->DdrBm + b];
    } else {
        Log("  dirty backup file (counter %lu, active %lu): whole segment", co, s->Counter);
        RtlFillMemory(s->Bm, s->N, 1);
    }
    if (!SetCounter(s, o, 0)) { ret = E_IO; goto out; }
    for (b = 0; b < s->N; ) {
        if (!s->Bm[b]) { b++; continue; }
        for (c = 0; b + c < s->N && s->Bm[b + c]; c++) {}
        if (!FRw(o, b * 1024, va + b * 1024, c * 1024, TRUE) || !FRw(o, s->D + 48 * b, va + s->D + 48 * b, 48 * c, TRUE)) {
            ret = E_IO; goto out;
        }
        b += c;
    }
    if (!FRw(o, s->L1Off, va + s->L1Off, s->L1Len, TRUE) || !FRw(o, s->FileBm, va + s->DdrBm, s->N, TRUE)) { ret = E_IO; goto out; }
    s->Counter++;
    if (!SetCounter(s, o, s->Counter)) { ret = E_IO; goto out; }
    RtlCopyMemory(s->Bm, va + s->DdrBm, s->N);
    Log("  committed to copy %lu (counter %lu)", ai ^ 1, s->Counter);
out:
    ZwClose(a);
    ZwClose(o);
    return ret;
}

// Create (0/6/9/11) and Open (1/7/10/12). Response 0x2f; the buffer's physical address goes at 0x12 (*ionOff).
static ULONG SnPartition(SN_MGR *m, const UCHAR *q, ULONG qlen, UCHAR *r, ULONG *ionOff, BOOLEAN create)
{
    UCHAR id = q[0];
    BOOLEAN skp = create ? (id == 6 || id == 11) : (id == 7 || id == 12);
    BOOLEAN sized = create ? (id == 9 || id == 11) : (id == 10 || id == 12);
    ULONG nseg = q[0x11], i, total = 0;
    int err = 0;
    UNREFERENCED_PARAMETER(qlen);
    r[0] = create ? 0x64 : 0x65;
    RtlCopyMemory(r + 1, q + 1, 16);
    r[0x11] = (!create && skp) ? 1 : (UCHAR)nseg;
    *ionOff = 0x12;
    if (nseg >= 6) { r[0x2e] = create ? 4 : 9; Log("  invalid number of segments %lu", nseg); return 0x2f; }
    if (m->NSeg) { Log("  clear old allocated segments"); MgrReset(m); }
    if (!SetUuid(m, q + 1)) { Log("  UUID redefinition (channel has %ws)", m->UuidHex); r[0x2e] = create ? 2 : 4; return 0x2f; }
    for (i = 0; i < nseg && !err; i++) {
        SN_SEG *s = &m->Seg[i];
        ULONG n = sized ? *(const ULONG *)(q + 0x82 + 4 * i) : 1024;
        if (!SegGeom(s, n, skp)) { Log("  segment %lu: bad size %lu blocks", i, n); err = E_INVAL; break; }
        s->BufOff = total;
        *(ULONG *)(r + 0x1a + 4 * i) = total;
        total += s->Size;
        SegPaths(m, s, i);
        s->Bm = (UCHAR *)ExAllocatePool2(POOL_FLAG_NON_PAGED, s->N, TAG);
        if (!s->Bm) { err = E_NOMEM; break; }
        Log("  segment %lu: %lu blocks, T %lu, %lu B in the buffer at +0x%lx, marker %lu B at %lu", i, n, s->T, s->Size, s->BufOff,
            s->MarkerLen, s->MarkerOff);
        if (create) {
            const UCHAR *mk = skp ? q + 0x12 : q + 0x32 + 16 * i;
            Log("  create %ws (counter 2) and _1 (counter 1), marker %s", s->Path[0], Hex(mk, s->MarkerLen));
            err = CreateSegFile(s, 0, 2, mk);
            if (!err) err = CreateSegFile(s, 1, 1, mk);
            s->Counter = 2;
        }
    }
    m->NSeg = i;
    if (!err && nseg) {
        m->Buf = PoolAlloc(total, &m->BufPa);
        if (!m->Buf) { Log("  no room for %lu B in the shared pool", total); err = E_NOBUFS; }
        else m->BufSize = total;
    } else if (!err) {
        err = E_NOBUFS;
    }
    for (i = 0; i < nseg && !err && !create; i++) {
        SN_SEG *s = &m->Seg[i];
        const UCHAR *mk = skp ? q + 0x12 : q + 0x32 + 16 * i;
        HANDLE a, o;
        ULONG ai;
        err = OpenFiles(s, mk, &a, &o, &ai);
        if (err) break;
        RtlFillMemory(s->Bm, s->N, 1);
        err = LoadSeg(m, s, a, s->Bm);
        if (!err) Log("  segment %lu loaded from copy %lu (counter %lu)", i, ai, s->Counter);
        ZwClose(a);
        ZwClose(o);
    }
    if (!err && m->Buf) {
        for (i = nseg; i < SN_MAXSEG; i++) {        // removeInvalidSegmentsFiles(): stops at the first index with no file
            static WCHAR p0[192], p1[192];
            RtlStringCbPrintfW(p0, sizeof(p0), L"%s\\%s_%lu_0", SN_DIR, m->UuidHex, i);
            RtlStringCbPrintfW(p1, sizeof(p1), L"%s\\%s_%lu_1", SN_DIR, m->UuidHex, i);
            if (!FExists(p0) && !FExists(p1)) break;
            FDelete(p1);
            FDelete(p0);
        }
        Log("  partition %ws %s: %lu segments, buffer %lu B at pa 0x%llx", m->UuidHex, create ? "created" : "opened", nseg,
            m->BufSize, m->BufPa);
        return 0x2f;
    }
    Log("  %s partition failed (%d)", create ? "create" : "open", err);
    MgrReset(m);
    ClearUuid(m);
    switch (err) {
    case E_INVAL:  r[0x2e] = create ? 2 : 4; break;
    case E_EXIST:  r[0x2e] = 7; break;
    case E_BUSY:   r[0x2e] = 6; break;
    case E_NOBUFS: r[0x2e] = 3; break;
    case E_NOENT:  r[0x2e] = create ? 9 : 8; break;
    case E_BADMSG: r[0x2e] = create ? 9 : 2; break;
    default:       r[0x2e] = 9; break;
    }
    return 0x2f;
}

// Commit (2/8) into rsp of 0x12 bytes {0x66, .., [0x11] status}. Also the work of AsyncCommit (4).
static void SnCommit(SN_MGR *m, const UCHAR *q, UCHAR *r)
{
    BOOLEAN skp = q[0] == 8;
    ULONG n = q[0x11], i;
    int err = 0;
    r[0] = 0x66;
    r[0x11] = 0;
    if (n >= 6) { r[0x11] = 4; Log("  invalid message parameters (%lu segments)", n); return; }
    if (!m->HasUuid || !m->NSeg) { Log("  partition doesn't exist"); r[0x11] = 9; return; }
    if (RtlCompareMemory(m->Uuid, q + 1, 16) != 16) { Log("  invalid uuid"); r[0x11] = 9; return; }
    if (m->NSeg < n) { Log("  invalid number of segments"); r[0x11] = 9; return; }
    for (i = 0; i < n && !err; i++) {
        ULONG si = q[0x12 + 17 * i];
        if (si >= m->NSeg) { Log("  invalid segment number segs[%lu]=%lu", i, si); err = E_INVAL; break; }
        Log("  commit segment %lu", si);
        err = CommitSeg(m, &m->Seg[si], EntryMarker(q, i, skp));
    }
    if (err) { Log("  fail to update segment data (%d): SP should issue ABORT", err); r[0x11] = 9; }
}

static void SnAbort(SN_MGR *m, const UCHAR *q, UCHAR *r)
{
    ULONG n = q[0x11], i;
    int err = 0;
    r[0] = 0x67;
    r[0x11] = 0;
    if (n >= 6) { r[0x11] = 4; return; }
    if (!m->HasUuid || !m->NSeg || RtlCompareMemory(m->Uuid, q + 1, 16) != 16 || m->NSeg < n) {
        Log("  abort: partition doesn't exist / invalid uuid or segments"); r[0x11] = 9; return;
    }
    for (i = 0; i < n && !err; i++) {
        ULONG si = q[0x12 + 17 * i], ai;
        SN_SEG *s;
        HANDLE a, o;
        if (si >= m->NSeg) { err = E_INVAL; break; }
        s = &m->Seg[si];
        err = OpenFiles(s, q + 0x13 + 17 * i, &a, &o, &ai);
        if (err) break;
        err = LoadSeg(m, s, a, SegVa(m, s) + s->DdrBm);    // reload the blocks the SPU flagged, from the active copy
        if (!err) Log("  segment %lu restored from copy %lu", si, ai);
        ZwClose(a);
        ZwClose(o);
    }
    if (err) { Log("  fail to abort segments data (%d)", err); r[0x11] = 9; }
}

// ScratchBuffer: 13 = scratch database address, 14 = per-app scratch buffer. Response 0x20, physical address at 2.
static void SnScratch(const UCHAR *q, UCHAR *r, ULONG64 *pa)
{
    r[0] = 0x6a; r[1] = 3; r[0x1f] = 0;
    *pa = 0;
    if (q[0] == 13) {
        if (!Sbdb) {
            Sbdb = PoolAlloc(PAGE_SIZE, &SbdbPa);
            if (!Sbdb) { Log("  scratch database not allocated"); r[0x1f] = 3; return; }
            r[0xa] = 1;
        }
        *(ULONG *)(r + 0x1b) = PAGE_SIZE;
        *pa = SbdbPa;
        Log("  scratch database %s, pa 0x%llx", r[0xa] ? "allocated now" : "already allocated", SbdbPa);
        return;
    }
    {
        const UCHAR *id = q + 0xb;
        ULONG want = *(const ULONG *)(q + 0x1b), i, e = 3;
        RtlCopyMemory(r + 0xb, id, 16);
        if (!Sbdb) { Log("  scratch database not exist"); r[0x1f] = 4; return; }
        for (i = 0; i < 3 && e == 3; i++)
            if (*(LONG *)(Sbdb + 0x28 * i + 0x10) >= 1 && RtlCompareMemory(Sbdb + 0x28 * i, id, 16) == 16) e = i;
        for (i = 0; i < 3 && e == 3; i++)
            if (*(LONG *)(Sbdb + 0x28 * i + 0x10) == 0) e = i;
        if (e == 3) { Log("  scratch database has no free place"); r[0x1f] = 4; return; }
        if (*(LONG *)(Sbdb + 0x28 * e + 0x10) >= 1) {
            if (*(ULONG *)(Sbdb + 0x28 * e + 0x14) < want || !SbBuf[e]) { Log("  no scratch buffer of %lu B", want); r[0x1f] = 4; return; }
        } else {
            SbBuf[e] = PoolAlloc(want, &SbPa[e]);
            if (!SbBuf[e]) { Log("  no room for a scratch buffer of %lu B", want); r[0x1f] = 3; return; }
            RtlCopyMemory(Sbdb + 0x28 * e, id, 16);
            *(LONG *)(Sbdb + 0x28 * e + 0x10) = 100 + (LONG)e;     // Android keeps an ion fd here; any value >= 1
            *(ULONG *)(Sbdb + 0x28 * e + 0x14) = want;
            Sbdb[0x78]++;
            r[0xa] = 1;
        }
        *pa = SbPa[e];
        Log("  app scratch buffer %lu (%lu B) %s, pa 0x%llx", e, want, r[0xa] ? "created" : "found", SbPa[e]);
    }
}

// setNvmManagerState() after each answer to an SKP operation (logging only: in Android it signals nvm_ready to spdaemon).
static void SnState2(UCHAR id)
{
    ULONG old = SnState;
    if (SnState == 4) return;
    switch (id) {
    case 6: case 11: SnState = 1; break;
    case 7: case 12: SnState = 2; break;
    case 8: if (SnState == 1) SnState = 3; else if (SnState == 2 || SnState == 3) SnState = 4; break;
    case 15: SnState = 4; break;
    default: break;
    }
    if (SnState != old) Log("  nvm state %lu -> %lu%s", old, SnState, SnState == 4 ? ": SKP segment opened/created, NVM READY" : "");
#ifndef Q2Q_HOST_TEST
    if (SnState == 4 && old != 4) { ArmSpssOnce(); PublishNvmReady(); }
#endif
}

// One sec_nvm request (payload after the spcom header) on channel lcid.
static void SecNvm(ULONG lcid, ULONG txn, const UCHAR *q, ULONG qlen)
{
    SN_MGR *m = &Mgr[lcid];
    UCHAR *r = Rsp + 8;
    ULONG rlen = 0, ionOff = 0;
    ULONG64 pa = 0;
    BOOLEAN ion = FALSE, async = FALSE, skp = FALSE;
    UCHAR id;
    if (qlen < 1) return;
    id = q[0];
    RtlZeroMemory(Rsp, sizeof(Rsp));
    *(ULONG *)(Rsp + 4) = txn;
    Log("sec_nvm '%s' txn %lu reqId %u (%lu B)", ChName(lcid), txn, id, qlen);
    switch (id) {
    case 0: case 6: case 9: case 11:
    case 1: case 7: case 10: case 12: {
        BOOLEAN create = (id == 0 || id == 6 || id == 9 || id == 11);
        BOOLEAN sized = (id == 9 || id == 11 || id == 10 || id == 12);
        if (qlen < 0x82 || (sized && qlen < 0x96)) { Log("  invalid request buffer (%lu B): not answered", qlen); return; }
        skp = (id == 6 || id == 11 || id == 7 || id == 12);
        rlen = SnPartition(m, q, qlen, r, &ionOff, create);
        ion = m->Buf != NULL;
        pa = m->BufPa;
        break;
    }
    case 2: case 8:
        if (qlen != 0x87) { Log("  invalid request buffer (%lu B): not answered", qlen); return; }
        skp = id == 8;
        SnCommit(m, q, r);
        rlen = 0x12;
        break;
    case 4:
        if (qlen != 0x87) { Log("  invalid request buffer (%lu B): not answered", qlen); return; }
        r[0] = 0x68;
        if (m->AsyncHave) { Log("  async response is waiting for delivery"); r[1] = 1; }
        else async = TRUE;
        rlen = 2;
        break;
    case 3:
        if (qlen < 0x67) { Log("  invalid request buffer (%lu B): not answered", qlen); return; }
        SnAbort(m, q, r);
        rlen = 0x12;
        break;
    case 5:
        if (qlen < 2) return;
        if (q[1] != 3 && q[1] != 4) { Log("  NVM version mismatch: requested %u, supported {3, 4}: not answered", q[1]); return; }
        r[0] = 0x69;
        r[0x13] = 1;                              // no async commit in progress
        if (m->AsyncHave) { RtlCopyMemory(r + 1, m->AsyncRsp, 0x12); m->AsyncHave = FALSE; Log("  delivering the async commit response"); }
        rlen = 0x15;
        break;
    case 13: case 14:
        if (qlen < 0x20) { Log("  invalid request buffer (%lu B): not answered", qlen); return; }
        SnScratch(q, r, &pa);
        ion = TRUE;
        ionOff = 2;
        rlen = 0x20;
        break;
    case 15:
        skp = TRUE;
        r[0] = 0x6b;
        rlen = 2;
        break;
    default:
        Log("  unknown reqId %u: not answered (SPU will time out)", id);
        return;
    }
    if (ion && pa) *(ULONG64 *)(r + ionOff) = pa;      // spcom send_modified: the physical address of the shared buffer
    Reply(lcid, Rsp, 8 + rlen);
    if (skp) SnState2(id);
    if (async) {                                   // AsyncCommitOp: answered first, then the commit, then the done flags
        ULONG n = q[0x11], i;
        Log("  async commit start");
        RtlZeroMemory(m->AsyncRsp, sizeof(m->AsyncRsp));
        SnCommit(m, q, m->AsyncRsp);
        m->AsyncRsp[0] = 0x66;
        m->AsyncHave = TRUE;
        if (m->Buf && n < 6 && n <= m->NSeg)
            for (i = 0; i < n; i++) {
                ULONG si = q[0x12 + 17 * i];
                if (si < m->NSeg) SegVa(m, &m->Seg[si])[m->Seg[si].T - 1] = 1;
            }
        KeMemoryBarrier();
        Log("  async commit done, status %u", m->AsyncRsp[0x11]);
    }
}

#ifndef Q2Q_HOST_TEST

/* ============================ SPL listener (sp10) ============================ */
/*
 * sp10 (2026-12-10). LAHAINA needs no SP app load: spdaemon's table (asym 0x1040007, crypt/keym 0x60004) never
 * matches the SoC mask 0x100000 of LAHAINA, so Android loads nothing (cryptoapp and sp_keymaster are part of spss1p and the SPU
 * opens their channels by itself); the sp7-sp9 loader is gone (LOAD_APP answered -8).
 *
 * What the SPU-backed secure world still needs from HLOS is the SPL listener 0xB000 of Android's libspl (RE of spl_start /
 * spl_dispatch): a QSEE listener with a 1 KiB buffer; request {u32 cmd, u32 unused, u32 timeout_ms}, reply {u32 cmd, u32 status}.
 * cmd 0x777 = wait for the SPSS -> APSS interrupt (IPCC client 16 signal 1; stock /dev/qsee_ipc_irq_spss, poll() consumes a
 * latched IRQ) with timeout_ms (0 = no limit): 0xaa IRQ, 0xbb timeout, 0xcc SSR, 0xdd stop, 0xee I/O error; other commands 0xff.
 * Only a real IRQ yields 0xaa.
 *
 * Windows side (RE of QcTrEE.sys, WindowsTrustedRT.sys and the BSP OS service qcsecapp.sys):
 *   - QcTrEE registers an EXTERNAL listener for every key Services\QcTrEE\Parameters\OsServices\{guid} (ListenerId, BufferSize)
 *     once WindowsTrustedRT opens the TrEE OS service {guid} (device interface of that GUID, PnP arrival notification);
 *   - each listener request reaches the OS service as IRP_MJ_INTERNAL_DEVICE_CONTROL IOCTL_TR_EXECUTE_FUNCTION 0x568004
 *     (METHOD_BUFFERED, input TR_SERVICE_REQUEST 0x30 B {u32 if, major, minor, function; u64 in, in size, out, out size}
 *     pointing at QcTrEE's listener buffer, output {u32 if; u64 bytes written}); IOCTL_TR_SERVICE_QUERY 0x560000 returns
 *     {1, 1, 1} as qcsecapp does.
 * This driver reports a root device (IoReportDetectedDevice), registers the interface {9B73E85E-CA62-4CCE-A9BB-016E362D7F18}
 * and serves 0xB000 there. The IRQ comes from qcipcc8350's query interface {2130E2EE-62F7-4E86-AF75-0AA920EF6422} (0x50 B:
 * Attach(&handle, 0 = MPROC), RegisterSignals(handle, client 16, signal 1..1, callback(ctx, client, signal), ctx)). The
 * callback only latches the IRQ and queues a DPC that sets the event. With the device present the driver cannot be unloaded
 * (no DriverUnload); it stays until the reboot.
 */
#define SPL_CMD_WAIT        0x777
#define SPL_WAIT_CAP_MS     10000
#define IOCTL_TR_QUERY      0x560000
#define IOCTL_TR_EXECUTE    0x568004

static GUID SplServiceGuid = { 0x9b73e85e, 0xca62, 0x4cce, { 0xa9, 0xbb, 0x01, 0x6e, 0x36, 0x2d, 0x7f, 0x18 } };
static GUID IpccIfaceGuid  = { 0x2130e2ee, 0x62f7, 0x4e86, { 0xaf, 0x75, 0x0a, 0xa9, 0x20, 0xef, 0x64, 0x22 } };

typedef NTSTATUS (*IPCC_ATTACH)(PVOID *Handle, LONG Index);
typedef NTSTATUS (*IPCC_REGISTER)(PVOID Handle, LONG Client, ULONG SigLo, ULONG SigHi, PVOID Callback, PVOID Context);
typedef struct {
    INTERFACE     Hdr;          // Size 0x50, Version 1
    IPCC_ATTACH   Attach;       // +0x20
    PVOID         Detach;       // +0x28
    IPCC_REGISTER Register;     // +0x30
    PVOID         Unregister;   // +0x38
    PVOID         Other[2];     // +0x40, +0x48
} IPCC_IFACE;
C_ASSERT(sizeof(IPCC_IFACE) == 0x50);

typedef struct { ULONG If, Major, Minor, Function; ULONG64 In, InSize, Out, OutSize; } TR_REQUEST;
C_ASSERT(sizeof(TR_REQUEST) == 0x30);

static IPCC_IFACE      Ipcc16;
static PVOID           IpccHandle;
static BOOLEAN         SplIrqOk;
static LONG            SplPending, SplIrqs, SplReqs, SplWaitsIrq, SplWaitsTimeout;   // under SplLock
static KSPIN_LOCK      SplLock;     // (this toolchain emits out-of-line calls for the Interlocked* intrinsics on ARM64)
static KEVENT          SplEvent;
static KDPC            SplDpc;
static PDEVICE_OBJECT  SplPdo, SplFdo, SplLower;
static UNICODE_STRING  SplLink;
static BOOLEAN         SplLinkOn;
static KEVENT          SplStarted;      // sp13: set by START_DEVICE

/* sp10 (coordinator): ESP breadcrumbs before each risky step, so a crash still leaves the last step on the ESP (FAT, read from
 * TWRP). The kit writes the ESP volume (\\?\Volume{...}\ of partition 37, identified by the hook) to
 * Services\Q2qSpss\Parameters\EspCrumbDir before 'sc start'; only a path "\??\Volume{...}\" is accepted, the file is
 * <volume>\q2q\sp1x-drv.txt, opened, appended (write-through), flushed and closed for every crumb. */
static WCHAR   CrumbPath[160];

static void CrumbInit(PUNICODE_STRING regPath)
{
    static WCHAR keyPath[300];
    static UCHAR info[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + 160 * sizeof(WCHAR)];
    UNICODE_STRING k, v;
    OBJECT_ATTRIBUTES oa;
    HANDLE h;
    ULONG got = 0;
    KEY_VALUE_PARTIAL_INFORMATION *pi = (KEY_VALUE_PARTIAL_INFORMATION *)info;
    NTSTATUS st;
    if (!regPath || !NT_SUCCESS(RtlStringCbPrintfW(keyPath, sizeof(keyPath), L"%wZ\\Parameters", regPath))) return;
    RtlInitUnicodeString(&k, keyPath);
    InitializeObjectAttributes(&oa, &k, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwOpenKey(&h, KEY_QUERY_VALUE, &oa))) { Log("crumb: no Parameters key: no ESP crumbs"); return; }
    RtlInitUnicodeString(&v, L"EspCrumbDir");
    st = ZwQueryValueKey(h, &v, KeyValuePartialInformation, pi, sizeof(info) - sizeof(WCHAR), &got);
    ZwClose(h);
    if (!NT_SUCCESS(st) || pi->Type != REG_SZ || pi->DataLength < 2 * 12 || pi->DataLength > 100 * sizeof(WCHAR)) {
        Log("crumb: EspCrumbDir unusable (0x%08lx): no ESP crumbs", st); return;
    }
    {
        WCHAR *d = (WCHAR *)pi->Data;
        d[pi->DataLength / sizeof(WCHAR)] = 0;
        if (wcsncmp(d, L"\\??\\Volume{", 11) || d[wcslen(d) - 1] != L'\\') { Log("crumb: EspCrumbDir %ws refused", d); return; }
        RtlStringCbPrintfW(CrumbPath, sizeof(CrumbPath), L"%sq2q\\sp1x-drv.txt", d);
    }
    Log("crumb: ESP file %ws", CrumbPath);
}

static void Crumb(const char *step)
{
    static char line[160];
    UNICODE_STRING u;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK io;
    LARGE_INTEGER end;
    HANDLE h;
    size_t n = 0;
    if (!CrumbPath[0] || KeAreAllApcsDisabled()) return;
    RtlStringCbPrintfA(line, sizeof(line) - 2, "%llu ms %s", KeQueryInterruptTime() / 10000, step);
    RtlStringCbLengthA(line, sizeof(line) - 2, &n);
    line[n++] = '\r'; line[n++] = '\n';
    RtlInitUnicodeString(&u, CrumbPath);
    InitializeObjectAttributes(&oa, &u, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    if (!NT_SUCCESS(ZwCreateFile(&h, FILE_APPEND_DATA | SYNCHRONIZE, &oa, &io, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ, FILE_OPEN_IF,
                                 FILE_SYNCHRONOUS_IO_NONALERT | FILE_WRITE_THROUGH | FILE_NON_DIRECTORY_FILE, NULL, 0))) return;
    end.HighPart = -1; end.LowPart = FILE_WRITE_TO_END_OF_FILE;
    ZwWriteFile(h, NULL, NULL, NULL, &io, line, (ULONG)n, &end, NULL);
    ZwFlushBuffersFile(h, &io);
    ZwClose(h);
}

/* sp13: the daily SPU path. Q2qSpssPilDxe is one-shot (\q2q\spss-pil.once on the ESP, consumed before it touches anything);
 * once the SPU has reached NVM READY in this boot, the marker is written again so that the next boot also starts the SPU.
 * A boot that dies before that leaves no marker: the next one runs without the SPU (safe fallback, as the IPA marker). */
static void ArmSpssOnce(void)
{
    static WCHAR path[180];
    static const char text[] = "q2qspss: re-armed after NVM READY\r\n";
    UNICODE_STRING u;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK io;
    HANDLE h;
    NTSTATUS st;
    size_t n = 0;
    if (!CrumbPath[0]) { Log("spss-pil.once: no ESP path: not re-armed"); return; }
    RtlStringCbCopyW(path, sizeof(path), CrumbPath);
    RtlStringCbLengthW(path, sizeof(path), &n);
    n /= sizeof(WCHAR);
    while (n && path[n - 1] != L'\\') n--;          // keep "<volume>\q2q\"
    path[n] = 0;
    RtlStringCbCatW(path, sizeof(path), L"spss-pil.once");
    RtlInitUnicodeString(&u, path);
    InitializeObjectAttributes(&oa, &u, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwCreateFile(&h, GENERIC_WRITE | SYNCHRONIZE, &oa, &io, NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF,
                      FILE_SYNCHRONOUS_IO_NONALERT | FILE_WRITE_THROUGH | FILE_NON_DIRECTORY_FILE, NULL, 0);
    if (NT_SUCCESS(st)) {
        st = ZwWriteFile(h, NULL, NULL, NULL, &io, (PVOID)text, (ULONG)sizeof(text) - 1, NULL, NULL);
        ZwFlushBuffersFile(h, &io);
        ZwClose(h);
    }
    Log("spss-pil.once %ws re-armed 0x%08lx", path, st);
}

/* sp14 (2026-12-13): NVM READY of this boot for user mode. The WinBio adapter (q2qfp_secure.c) waits for it before
 * the secure start-up: the SPL interface is enabled before GLINK even starts, and the HwVault credential 11 needs the SPU apps
 * (after NVM READY); a failed attempt would spend the one CORE_OPEN of the K250A power cycle. Volatile key
 * Services\Q2qSpss\Boot (gone at the next boot), value NvmReady = 1. */
static WCHAR RegPathBuf[260];
static void PublishNvmReady(void)
{
    static WCHAR keyPath[300];
    UNICODE_STRING k, v;
    OBJECT_ATTRIBUTES oa;
    HANDLE h;
    ULONG one = 1;
    NTSTATUS st = STATUS_INVALID_PARAMETER;
    if (RegPathBuf[0] && NT_SUCCESS(RtlStringCbPrintfW(keyPath, sizeof(keyPath), L"%ws\\Boot", RegPathBuf))) {
        RtlInitUnicodeString(&k, keyPath);
        InitializeObjectAttributes(&oa, &k, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
        st = ZwCreateKey(&h, KEY_SET_VALUE, &oa, 0, NULL, REG_OPTION_VOLATILE, NULL);
        if (NT_SUCCESS(st)) {
            RtlInitUnicodeString(&v, L"NvmReady");
            st = ZwSetValueKey(h, &v, 0, REG_DWORD, &one, sizeof(one));
            ZwClose(h);
        }
    }
    Log("nvm ready: published (Boot\\NvmReady) 0x%08lx", st);
}

static const char *SplHex(const UCHAR *d, ULONG n)      // own buffer: called from the IRP path, not from the pump
{
    static char hex[2 * 48 + 4];
    ULONG i;
    if (n > 48) n = 48;
    for (i = 0; i < n; i++) RtlStringCbPrintfA(hex + 2 * i, sizeof(hex) - 2 * i, "%02x", d[i]);
    hex[2 * n] = 0;
    return hex;
}

static VOID SplDpcRoutine(PKDPC dpc, PVOID ctx, PVOID a1, PVOID a2)
{
    UNREFERENCED_PARAMETER(dpc); UNREFERENCED_PARAMETER(ctx); UNREFERENCED_PARAMETER(a1); UNREFERENCED_PARAMETER(a2);
    KeSetEvent(&SplEvent, 0, FALSE);
}

// qcipcc callback (its dispatch path runs at <= DISPATCH_LEVEL: it takes its own lock with KeAcquireSpinLockRaiseToDpc):
// latch the IRQ like the stock bridge, no logging here.
static VOID SplIpccCallback(PVOID ctx, ULONG client, ULONG signal)
{
    KIRQL old;
    UNREFERENCED_PARAMETER(ctx);
    if (client != 16 || signal != 1) return;
    KeAcquireSpinLock(&SplLock, &old);
    SplIrqs++;
    SplPending = 1;
    KeReleaseSpinLock(&SplLock, old);
    KeInsertQueueDpc(&SplDpc, NULL, NULL);
}

// counter += 1 (and the latched IRQ consumed when take) under the lock; returns the new counter / the latch
static LONG SplBump(LONG *counter)
{
    KIRQL old;
    LONG v;
    KeAcquireSpinLock(&SplLock, &old);
    v = ++*counter;
    KeReleaseSpinLock(&SplLock, old);
    return v;
}

static BOOLEAN SplTake(void)
{
    KIRQL old;
    BOOLEAN v;
    KeAcquireSpinLock(&SplLock, &old);
    v = SplPending != 0;
    SplPending = 0;
    if (v) SplWaitsIrq++;
    KeReleaseSpinLock(&SplLock, old);
    return v;
}

static void SplIpccInit(void)
{
    PWSTR list = NULL;
    UNICODE_STRING link;
    PFILE_OBJECT fo = NULL;
    PDEVICE_OBJECT dev = NULL, top;
    PIRP irp;
    KEVENT ev;
    IO_STATUS_BLOCK iosb;
    PIO_STACK_LOCATION sl;
    NTSTATUS st;
    Crumb("pre ipcc IoGetDeviceInterfaces + open");
    st = IoGetDeviceInterfaces(&IpccIfaceGuid, NULL, 0, &list);
    if (!NT_SUCCESS(st) || !list || !*list) { Log("spl ipcc: no qcipcc interface (0x%08lx)", st); if (list) ExFreePool(list); return; }
    RtlInitUnicodeString(&link, list);
    st = IoGetDeviceObjectPointer(&link, FILE_READ_DATA, &fo, &dev);
    Log("spl ipcc: interface %wZ open 0x%08lx", &link, st);
    ExFreePool(list);
    if (!NT_SUCCESS(st)) return;
    top = IoGetAttachedDeviceReference(dev);
    KeInitializeEvent(&ev, NotificationEvent, FALSE);
    RtlZeroMemory(&Ipcc16, sizeof(Ipcc16));
    irp = IoBuildSynchronousFsdRequest(IRP_MJ_PNP, top, NULL, 0, NULL, &ev, &iosb);
    if (!irp) { Log("spl ipcc: no IRP"); ObDereferenceObject(top); ObDereferenceObject(fo); return; }
    irp->IoStatus.Status = STATUS_NOT_SUPPORTED;
    sl = IoGetNextIrpStackLocation(irp);
    sl->MinorFunction = IRP_MN_QUERY_INTERFACE;
    sl->Parameters.QueryInterface.InterfaceType = &IpccIfaceGuid;
    sl->Parameters.QueryInterface.Size = sizeof(IPCC_IFACE);
    sl->Parameters.QueryInterface.Version = 1;
    sl->Parameters.QueryInterface.Interface = (PINTERFACE)&Ipcc16;
    sl->Parameters.QueryInterface.InterfaceSpecificData = NULL;
    Crumb("pre ipcc QUERY_INTERFACE");
    st = IoCallDriver(top, irp);
    if (st == STATUS_PENDING) { KeWaitForSingleObject(&ev, Executive, KernelMode, FALSE, NULL); st = iosb.Status; }
    ObDereferenceObject(top);
    ObDereferenceObject(fo);      // the interface holds its own reference (InterfaceReference); never dereferenced
    Log("spl ipcc: QUERY_INTERFACE 0x%08lx size %u version %u attach %p register %p", st, Ipcc16.Hdr.Size, Ipcc16.Hdr.Version,
        Ipcc16.Attach, Ipcc16.Register);
    if (!NT_SUCCESS(st) || !Ipcc16.Attach || !Ipcc16.Register) return;
    Crumb("pre ipcc Attach(MPROC)");
    st = Ipcc16.Attach(&IpccHandle, 0);
    Log("spl ipcc: Attach(MPROC) 0x%08lx handle %p", st, IpccHandle);
    if (!NT_SUCCESS(st) || !IpccHandle) return;
    Crumb("pre ipcc RegisterSignals(16, 1)");
    st = Ipcc16.Register(IpccHandle, 16, 1, 1, (PVOID)SplIpccCallback, NULL);
    Log("spl ipcc: RegisterSignals(client 16, signal 1) 0x%08lx", st);
    SplIrqOk = NT_SUCCESS(st);
    Crumb(SplIrqOk ? "ipcc 16:1 registered" : "ipcc 16:1 NOT registered");
}

// 0x777: 0xaa only for an IRQ latched since the previous wait (or during this one).
static ULONG SplWait(ULONG tmoMs)
{
    LARGE_INTEGER t;
    ULONG cap = (tmoMs == 0 || tmoMs > SPL_WAIT_CAP_MS) ? SPL_WAIT_CAP_MS : tmoMs;
    ULONGLONG end = KeQueryInterruptTime() + (ULONGLONG)cap * 10000;
    if (!SplIrqOk) return 0xee;
    for (;;) {
        ULONGLONG now;
        if (SplTake()) return 0xaa;
        if (KeAreAllApcsDisabled()) return 0xee;
        now = KeQueryInterruptTime();
        if (now >= end) { SplBump(&SplWaitsTimeout); return 0xbb; }
        t.QuadPart = -(LONGLONG)(end - now);
        KeWaitForSingleObject(&SplEvent, Executive, KernelMode, FALSE, &t);
    }
}

static BOOLEAN SplKva(ULONG64 p, ULONG64 n)
{
    UCHAR *a = (UCHAR *)(ULONG_PTR)p;
    if (!p || n < 8 || n > 0x20000 || (ULONG_PTR)a < (ULONG_PTR)MmSystemRangeStart) return FALSE;
    return MmIsAddressValid(a) && MmIsAddressValid(a + n - 1);
}

// One listener request (IOCTL_TR_EXECUTE_FUNCTION). Returns the bytes of the reply.
static ULONG SplServe(const TR_REQUEST *r)
{
    UCHAR *in = (UCHAR *)(ULONG_PTR)r->In, *out = (UCHAR *)(ULONG_PTR)r->Out;
    ULONG cmd, tmo, status, n = (ULONG)SplBump(&SplReqs);
    if (!SplKva(r->In, r->InSize)) { Log("spl #%lu: input buffer %p size %llu not usable: no reply", n, in, r->InSize); return 0; }
    if (!SplKva(r->Out, r->OutSize)) out = in;
    cmd = *(ULONG *)in;
    tmo = r->InSize >= 12 ? *(ULONG *)(in + 8) : 0;
    Log("spl #%lu: request %s (cmd 0x%lx timeout %lu ms) irqs so far %ld", n, SplHex(in, r->InSize < 16 ? (ULONG)r->InSize : 16), cmd, tmo,
        SplIrqs);
    status = cmd == SPL_CMD_WAIT ? SplWait(tmo) : 0xff;
    *(ULONG *)out = cmd;
    *(ULONG *)(out + 4) = status;
    Log("spl #%lu: reply cmd 0x%lx status 0x%lx (irqs %ld)", n, cmd, status, SplIrqs);
    return 8;
}

static NTSTATUS SplComplete(PIRP irp, NTSTATUS st, ULONG_PTR info)
{
    irp->IoStatus.Status = st;
    irp->IoStatus.Information = info;
    IoCompleteRequest(irp, IO_NO_INCREMENT);
    return st;
}

static NTSTATUS SplIoctl(PDEVICE_OBJECT dev, PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    ULONG code = sl->Parameters.DeviceIoControl.IoControlCode, inLen = sl->Parameters.DeviceIoControl.InputBufferLength;
    ULONG outLen = sl->Parameters.DeviceIoControl.OutputBufferLength;
    UCHAR *buf = (UCHAR *)irp->AssociatedIrp.SystemBuffer;
    UNREFERENCED_PARAMETER(dev);
    if (code == IOCTL_TR_QUERY) {
        Crumb("os service SERVICE_QUERY");
        Log("spl os service: %s SERVICE_QUERY out %lu", sl->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL ? "internal" : "user", outLen);
        if (!buf || outLen < 12) return SplComplete(irp, STATUS_BUFFER_TOO_SMALL, 0);
        ((ULONG *)buf)[0] = 1; ((ULONG *)buf)[1] = 1; ((ULONG *)buf)[2] = 1;
        return SplComplete(irp, STATUS_SUCCESS, 12);
    }
    if (code == IOCTL_TR_EXECUTE) {
        static TR_REQUEST r;
        ULONG got;
        if (irp->RequestorMode != KernelMode) { Log("spl os service: EXECUTE from user mode refused"); return SplComplete(irp, STATUS_ACCESS_DENIED, 0); }
        if (!buf || inLen < sizeof(r) || outLen < 0x10) {
            Log("spl os service: EXECUTE in %lu out %lu buffer %p: refused", inLen, outLen, buf);
            return SplComplete(irp, STATUS_INVALID_PARAMETER, 0);
        }
        RtlCopyMemory(&r, buf, sizeof(r));
        if (SplReqs < 8) Crumb("pre listener request (EXECUTE)");
        Log("spl os service: %s EXECUTE if %lu ver %lu.%lu function %lu in %p/%llu out %p/%llu",
            sl->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL ? "internal" : "user", r.If, r.Major, r.Minor, r.Function,
            (PVOID)(ULONG_PTR)r.In, r.InSize, (PVOID)(ULONG_PTR)r.Out, r.OutSize);
        got = SplServe(&r);
        RtlZeroMemory(buf, 0x10);
        ((ULONG *)buf)[0] = r.If;
        *(ULONG64 *)(buf + 8) = got;
        return SplComplete(irp, got ? STATUS_SUCCESS : STATUS_INVALID_PARAMETER, 0x10);
    }
    Log("spl os service: unknown %s ioctl 0x%08lx in %lu out %lu", sl->MajorFunction == IRP_MJ_INTERNAL_DEVICE_CONTROL ? "internal" : "user",
        code, inLen, outLen);
    return SplComplete(irp, STATUS_INVALID_DEVICE_REQUEST, 0);
}

static NTSTATUS SplCreateClose(PDEVICE_OBJECT dev, PIRP irp)
{
    UNREFERENCED_PARAMETER(dev);
    Log("spl os service: %s", IoGetCurrentIrpStackLocation(irp)->MajorFunction == IRP_MJ_CREATE ? "CREATE" :
        IoGetCurrentIrpStackLocation(irp)->MajorFunction == IRP_MJ_CLOSE ? "CLOSE" : "CLEANUP");
    return SplComplete(irp, STATUS_SUCCESS, 0);
}

static void SplLinkEnable(const char *when)
{
    NTSTATUS st;
    if (SplLinkOn || !SplLink.Buffer) return;
    st = IoSetDeviceInterfaceState(&SplLink, TRUE);
    SplLinkOn = NT_SUCCESS(st);
    Log("spl os service: interface %wZ enable (%s) 0x%08lx", &SplLink, when, st);
}

static NTSTATUS SplPnp(PDEVICE_OBJECT dev, PIRP irp)
{
    PIO_STACK_LOCATION sl = IoGetCurrentIrpStackLocation(irp);
    NTSTATUS st;
    UNREFERENCED_PARAMETER(dev);
    switch (sl->MinorFunction) {
    case IRP_MN_START_DEVICE:
        Crumb("pre os service START_DEVICE");
        st = IoForwardIrpSynchronously(SplLower, irp) ? irp->IoStatus.Status : STATUS_UNSUCCESSFUL;
        Log("spl os service: START_DEVICE lower 0x%08lx", st);
        if (NT_SUCCESS(st)) KeSetEvent(&SplStarted, 0, FALSE);     // sp13: the bring-up thread enables the interface
        return SplComplete(irp, st, irp->IoStatus.Information);
    case IRP_MN_QUERY_STOP_DEVICE:
    case IRP_MN_QUERY_REMOVE_DEVICE:
        Log("spl os service: QUERY_%s refused (the listener stays until the reboot)", sl->MinorFunction == IRP_MN_QUERY_STOP_DEVICE ? "STOP" : "REMOVE");
        return SplComplete(irp, STATUS_UNSUCCESSFUL, 0);
    case IRP_MN_SURPRISE_REMOVAL:
    case IRP_MN_REMOVE_DEVICE: {
        PDEVICE_OBJECT lower = SplLower;
        Log("spl os service: %s", sl->MinorFunction == IRP_MN_REMOVE_DEVICE ? "REMOVE_DEVICE" : "SURPRISE_REMOVAL");
        if (SplLinkOn) { IoSetDeviceInterfaceState(&SplLink, FALSE); SplLinkOn = FALSE; }
        irp->IoStatus.Status = STATUS_SUCCESS;
        IoSkipCurrentIrpStackLocation(irp);
        st = IoCallDriver(lower, irp);
        if (sl->MinorFunction == IRP_MN_REMOVE_DEVICE) { IoDetachDevice(lower); IoDeleteDevice(SplFdo); SplFdo = NULL; }
        return st;
    }
    default:
        IoSkipCurrentIrpStackLocation(irp);
        return IoCallDriver(SplLower, irp);
    }
}

static NTSTATUS SplPower(PDEVICE_OBJECT dev, PIRP irp)
{
    UNREFERENCED_PARAMETER(dev);
    PoStartNextPowerIrp(irp);
    IoSkipCurrentIrpStackLocation(irp);
    return PoCallDriver(SplLower, irp);
}

static NTSTATUS SplPassDown(PDEVICE_OBJECT dev, PIRP irp)
{
    UNREFERENCED_PARAMETER(dev);
    IoSkipCurrentIrpStackLocation(irp);
    return IoCallDriver(SplLower, irp);
}

// sp13: dispatch table of the PnP root device (Root\Q2qSpss, installed by q2qspss.inf).
static void SplSetup(PDRIVER_OBJECT drv)
{
    KeInitializeEvent(&SplEvent, SynchronizationEvent, FALSE);
    KeInitializeEvent(&SplStarted, NotificationEvent, FALSE);
    KeInitializeSpinLock(&SplLock);
    KeInitializeDpc(&SplDpc, SplDpcRoutine, NULL);
    drv->MajorFunction[IRP_MJ_CREATE] = SplCreateClose;
    drv->MajorFunction[IRP_MJ_CLOSE] = SplCreateClose;
    drv->MajorFunction[IRP_MJ_CLEANUP] = SplCreateClose;
    drv->MajorFunction[IRP_MJ_DEVICE_CONTROL] = SplIoctl;
    drv->MajorFunction[IRP_MJ_INTERNAL_DEVICE_CONTROL] = SplIoctl;
    drv->MajorFunction[IRP_MJ_PNP] = SplPnp;
    drv->MajorFunction[IRP_MJ_POWER] = SplPower;
    drv->MajorFunction[IRP_MJ_SYSTEM_CONTROL] = SplPassDown;
}

static VOID Bringup(PVOID ctx);

static NTSTATUS SplAddDevice(PDRIVER_OBJECT drv, PDEVICE_OBJECT pdo)
{
    NTSTATUS st;
    HANDLE th;
    if (SplFdo) { Log("spl os service: second AddDevice refused"); return STATUS_DEVICE_ALREADY_ATTACHED; }
    st = IoCreateDevice(drv, 0, NULL, FILE_DEVICE_UNKNOWN, FILE_DEVICE_SECURE_OPEN, FALSE, &SplFdo);
    if (!NT_SUCCESS(st)) { Log("spl os service: IoCreateDevice 0x%08lx", st); SplFdo = NULL; return st; }
    SplLower = IoAttachDeviceToDeviceStack(SplFdo, pdo);
    if (!SplLower) { Log("spl os service: attach failed"); IoDeleteDevice(SplFdo); SplFdo = NULL; return STATUS_NO_SUCH_DEVICE; }
    SplPdo = pdo;
    SplFdo->Flags |= DO_POWER_PAGABLE;
    SplFdo->Flags &= ~DO_DEVICE_INITIALIZING;
    st = IoRegisterDeviceInterface(pdo, &SplServiceGuid, NULL, &SplLink);
    Log("spl os service: AddDevice, IoRegisterDeviceInterface 0x%08lx %wZ (enabled only with the SPU up)", st, &SplLink);
    st = PsCreateSystemThread(&th, THREAD_ALL_ACCESS, NULL, NULL, NULL, Bringup, NULL);
    if (NT_SUCCESS(st)) Thread = th; else Log("bring-up thread failed 0x%08lx", st);
    return STATUS_SUCCESS;
}

/* ============================ RX dispatch ============================ */

// One command from the RX FIFO. Returns bytes consumed, 0 = incomplete (wait), MAXULONG = unknown command (stop).
static ULONG HandleOne(ULONG tail, ULONG avail)
{
    static ULONG m[4];
    ULONG need, cmd, p1, p2;
    if (avail < 8) return 0;
    RxPeek(tail, 0, m, 8);
    cmd = m[0] & 0xFFFF; p1 = m[0] >> 16; p2 = m[1];
    switch (cmd) {
    case CMD_VERSION:
        Log("rx VERSION v%lu features 0x%lx -> VERSION_ACK", p1, p2);
        SendCmd(CMD_VERSION_ACK, 1, p2 & 1);
        return 8;
    case CMD_VERSION_ACK:
        Log("rx VERSION_ACK v%lu features 0x%lx", p1, p2);
        return 8;
    case CMD_OPEN: {
        static char name[NAME_MAX];
        static char full[256];
        ULONG nlen = p2;
        RtlZeroMemory(name, sizeof(name));
        if (nlen == 0 || nlen > 255) { Log("rx OPEN rcid %lu bad name_len %lu", p1, nlen); return MAXULONG; }
        need = 8 + ((nlen + 7) & ~7U);
        if (avail < need) return 0;
        RxPeek(tail, 8, full, nlen);                     // whole name with its NUL, for our OPEN
        RtlCopyMemory(name, full, nlen < NAME_MAX ? nlen : NAME_MAX - 1);
        if (p1 == 0 || p1 >= MAX_CH) { Log("rx OPEN rcid %lu '%s' out of table: not answered", p1, name); return need; }
        RtlZeroMemory(&Ch[p1], sizeof(Ch[p1]));
        Ch[p1].Used = TRUE;
        RtlCopyMemory(Ch[p1].Name, name, sizeof(name));
        Log("rx OPEN rcid %lu '%s' -> OPEN_ACK, OPEN lcid %lu, 2 intents of 4096", p1, name, p1);
        SendCmd(CMD_OPEN_ACK, (USHORT)p1, 0);
        {
            ULONG om[2];
            om[0] = CMD_OPEN | (p1 << 16);
            om[1] = nlen;
            TxWrite(om, 8, full, nlen);                  // name with its NUL (nlen counts it)
        }
        SendIntents(p1, 2, 4096);
        return need;
    }
    case CMD_OPEN_ACK:
        if (p1 < MAX_CH) Ch[p1].Acked = 1;
        Log("rx OPEN_ACK lcid %lu '%s'", p1, ChName(p1));
        return 8;
    case CMD_CLOSE:
        Log("rx CLOSE rcid %lu '%s' -> CLOSE_ACK", p1, ChName(p1));
        SendCmd(CMD_CLOSE_ACK, (USHORT)p1, 0);
        return 8;
    case CMD_CLOSE_ACK:
        Log("rx CLOSE_ACK lcid %lu", p1);
        return 8;
    case CMD_INTENT: {
        static ULONG it[2];
        ULONG i, k;
        need = 8 + 8 * p2;
        if (p2 > 32) { Log("rx INTENT rcid %lu count %lu too large", p1, p2); return MAXULONG; }
        if (avail < need) return 0;
        for (i = 0; i < p2; i++) {
            RxPeek(tail, 8 + 8 * i, it, 8);
            Log("rx INTENT '%s' size %lu iid 0x%lx", ChName(p1), it[0], it[1]);
            if (p1 >= MAX_CH) continue;
            for (k = 0; k < MAX_RINT; k++)
                if (!Ch[p1].RInt[k].Valid) { Ch[p1].RInt[k].Valid = TRUE; Ch[p1].RInt[k].Free = TRUE; Ch[p1].RInt[k].Iid = it[1]; Ch[p1].RInt[k].Size = it[0]; break; }
        }
        if (p1 < MAX_CH) FlushPending(p1);
        return need;
    }
    case CMD_RX_DONE:
    case CMD_RX_DONE_W_REUSE: {
        ULONG k;
        Log("rx RX_DONE%s '%s' iid 0x%lx", cmd == CMD_RX_DONE ? "" : "_W_REUSE", ChName(p1), p2);
        if (p1 < MAX_CH) {
            for (k = 0; k < MAX_RINT; k++)
                if (Ch[p1].RInt[k].Valid && Ch[p1].RInt[k].Iid == p2) {
                    if (cmd == CMD_RX_DONE) Ch[p1].RInt[k].Valid = FALSE;     // consumed: the SPU announces new intents
                    else Ch[p1].RInt[k].Free = TRUE;
                }
            FlushPending(p1);
        }
        return 8;
    }
    case CMD_RX_INTENT_REQ:
        Log("rx RX_INTENT_REQ '%s' size %lu -> 1 intent + ACK granted", ChName(p1), p2);
        SendIntents(p1, 1, p2 < 4096 ? 4096 : p2);
        SendCmd(CMD_RX_INTENT_REQ_ACK, (USHORT)p1, 1);
        return 8;
    case CMD_RX_INTENT_REQ_ACK:
        Log("rx RX_INTENT_REQ_ACK '%s' granted %lu", ChName(p1), p2);
        return 8;
    case CMD_TX_DATA:
    case CMD_TX_DATA_CONT: {
        static UCHAR d[REQ_MAX];
        ULONG chunk, left, show;
        if (avail < 16) return 0;
        RxPeek(tail, 0, m, 16);
        chunk = m[2]; left = m[3];
        if (chunk > FIFO) { Log("rx TX_DATA '%s' chunk %lu too large", ChName(p1), chunk); return MAXULONG; }
        need = 16 + ((chunk + 7) & ~7U);
        if (avail < need) return 0;
        show = chunk < sizeof(d) ? chunk : sizeof(d);
        RxPeek(tail, 16, d, show);
        if (p1 < MAX_CH) { Ch[p1].Msgs++; Ch[p1].Bytes += chunk; }
        Log("rx %s '%s' liid 0x%lx chunk %lu left %lu data %s", cmd == CMD_TX_DATA ? "TX_DATA" : "TX_DATA_CONT", ChName(p1), p2, chunk,
            left, Hex(d, show));
        if (left == 0) SendCmd(CMD_RX_DONE_W_REUSE, (USHORT)p1, p2);    // our lcid == rcid
        if (left == 0 && cmd == CMD_TX_DATA && p1 < MAX_CH && chunk >= 9 && chunk <= REQ_MAX &&
            !strncmp(Ch[p1].Name, "sec_nvm_", 8))
            SecNvm(p1, *(ULONG *)(d + 4), d + 8, chunk - 8);
        else if (left || cmd == CMD_TX_DATA_CONT)
            Log("  multi-chunk message: not handled");
        return need;
    }
    case CMD_READ_NOTIF:
        Log("rx READ_NOTIF");
        return 8;
    case CMD_SIGNALS:
        Log("rx SIGNALS '%s' 0x%lx", ChName(p1), p2);
        return 8;
    default:
        Log("rx UNKNOWN cmd %lu p1 %lu p2 0x%lx: stop parsing", cmd, p1, p2);
        return MAXULONG;
    }
}

static VOID Pump(PVOID ctx)
{
    ULONG ms, head, tail, avail, used, idle = 0;
    BOOLEAN stopped = FALSE;
    UNREFERENCED_PARAMETER(ctx);
    ExSetTimerResolution(10000, TRUE);
    MakeDir();
    PoolInit();
    Log("advertise: before 0x1885008 = 0x%llx, 0x1885010 = 0x%lx", READ_REGISTER_ULONG64((volatile ULONG64 *)(Adv + 8)),
        READ_REGISTER_ULONG((volatile ULONG *)(Adv + 0x10)));
    WrU32(&Cfg()->TxFifoSize, FIFO);
    WrU32(&Cfg()->RxFifoSize, FIFO);
    WrU32(&Cfg()->RxTail, 0);
    WrU32(&Cfg()->TxHead, 0);
    KeMemoryBarrier();
    {
        WRITE_REGISTER_ULONG64((volatile ULONG64 *)(Adv + 8), EdgePa);
        WRITE_REGISTER_ULONG((volatile ULONG *)(Adv + 0x10), EDGE_SIZE);
        Log("advertise: wrote 0x%llx / %lu, readback 0x%llx / %lu", EdgePa, EDGE_SIZE,
            READ_REGISTER_ULONG64((volatile ULONG64 *)(Adv + 8)), READ_REGISTER_ULONG((volatile ULONG *)(Adv + 0x10)));
    }
    SendCmd(CMD_VERSION, 1, 1);
    Kick();
    Log("tx VERSION v1 features 0x1 + IPCC 16:0");
    for (ms = 0; (Q2Q_RUN_SECONDS == 0 || ms < Q2Q_RUN_SECONDS * 1000) && !stopped; ) {
        LARGE_INTEGER t;
        head = RdU32(&Cfg()->RxHead);
        tail = RdU32(&Cfg()->RxTail);
        if (head >= FIFO || tail >= FIFO) { Log("rx indices corrupt head %lu tail %lu: stop", head, tail); break; }
        avail = (head >= tail) ? head - tail : FIFO - tail + head;
        used = avail ? HandleOne(tail, avail) : 0;
        if (used == MAXULONG) break;
        if (used) {
            tail += used;
            if (tail >= FIFO) tail -= FIFO;
            WrU32(&Cfg()->RxTail, tail);
            Kick();
            idle = 0;
            continue;
        }
        t.QuadPart = -10000;
        stopped = KeWaitForSingleObject(&StopEvent, Executive, KernelMode, FALSE, &t) == STATUS_SUCCESS;
        ms++;
        if (++idle == 10000) Log("idle 10 s at %lu ms (rx head %lu tail %lu, tx head %lu tail %lu)", ms, head, tail,
                                 RdU32(&Cfg()->TxHead), RdU32(&Cfg()->TxTail));
    }
    {
        ULONG i;
        for (i = 0; i < MAX_CH; i++) {
            if (Ch[i].Used) Log("channel %lu '%s' acked %lu msgs %lu bytes %lu pending %lu", i, Ch[i].Name, Ch[i].Acked, Ch[i].Msgs,
                                Ch[i].Bytes, Ch[i].PendLen);
            if (Mgr[i].HasUuid) Log("  nvm partition %ws: %lu segments, buffer %lu B at pa 0x%llx", Mgr[i].UuidHex, Mgr[i].NSeg,
                                    Mgr[i].BufSize, Mgr[i].BufPa);
        }
        Log("nvm state %lu", SnState);
        Log("spl: irq registered %u, irqs %ld, requests %ld, waits ended by irq %ld / timeout %ld", SplIrqOk, SplIrqs, SplReqs,
            SplWaitsIrq, SplWaitsTimeout);
    }
    Log("pump end after %lu ms%s", ms, stopped ? " (stop requested)" : "");
    ExSetTimerResolution(0, FALSE);
    PsTerminateSystemThread(STATUS_SUCCESS);
}

static VOID Unload(PDRIVER_OBJECT obj)
{
    UNREFERENCED_PARAMETER(obj);
    KeSetEvent(&StopEvent, 0, FALSE);
    if (Thread) {
        PVOID th = NULL;
        if (NT_SUCCESS(ObReferenceObjectByHandle(Thread, SYNCHRONIZE, *PsThreadType, KernelMode, &th, NULL))) {
            KeWaitForSingleObject(th, Executive, KernelMode, FALSE, NULL);
            ObDereferenceObject(th);
        }
        ZwClose(Thread);
    }
    // the edge mapping and the shared pool are kept: the SPU may keep using SMEM 478 and the shared buffers until the reboot
    if (LogFile) ZwClose(LogFile);
}

DRIVER_INITIALIZE DriverEntry;
static UNICODE_STRING RegPath;

/* sp13: everything that used to run in DriverEntry, in a system thread started by AddDevice (boot order: qcipcc and the file
 * systems may come later than this root device). Without a valid Q2qSpssProbe (the UEFI did not boot the SPU this boot) it
 * does nothing: no buffer, no IPCC registration, no listener interface. */
static VOID Bringup(PVOID ctx)
{
    ULONG len = sizeof(probe), attr = 0, i, size;
    ULONG64 addr;
    UNICODE_STRING var;
    NTSTATUS st;
    PHYSICAL_ADDRESS pa;
    LARGE_INTEGER t;
    UNREFERENCED_PARAMETER(ctx);
    Crumb("bring-up: start");
    RtlInitUnicodeString(&var, L"Q2qSpssProbe");
    st = ExGetFirmwareEnvironmentVariable(&var, &ProbeGuid, probe, &len, &attr);
    if (!NT_SUCCESS(st) || len < 148) { Log("Q2qSpssProbe unreadable: 0x%08lx len %lu: no SPU this boot, nothing done", st, len); PsTerminateSystemThread(STATUS_SUCCESS); }
    addr = *(ULONG64 *)(probe + 132);
    size = *(ULONG *)(probe + 140);
    Log("probe: stage %lu pil 0x%llx smem 0x%llx size %lu", *(ULONG *)(probe + 4), *(ULONG64 *)(probe + 80), addr, size);
    if (addr < SMEM_LO || addr + EDGE_SIZE > SMEM_HI || size != EDGE_SIZE || (addr & 7)) {
        Log("smem 478 address/size not valid: no SPU this boot, nothing done");
        PsTerminateSystemThread(STATUS_SUCCESS);
    }
    Bounce = (UCHAR *)ExAllocatePool2(POOL_FLAG_NON_PAGED, BOUNCE, TAG);
    if (!Bounce) { Log("no bounce buffer"); PsTerminateSystemThread(STATUS_SUCCESS); }
    Crumb("bring-up: SPU present; pre kmdma SCM assign");
    KmDmaInit(&RegPath);
    for (i = 0; i < 120 && !SplIrqOk; i++) {                  // qcipcc may start after this device
        SplIpccInit();
        if (SplIrqOk) break;
        t.QuadPart = -10LL * 1000 * 1000;
        KeDelayExecutionThread(KernelMode, FALSE, &t);
    }
    t.QuadPart = -10LL * 1000 * 1000 * 60;
    st = KeWaitForSingleObject(&SplStarted, Executive, KernelMode, FALSE, &t);
    Log("spl os service: device %s", st == STATUS_SUCCESS ? "started" : "NOT started in 60 s");
    if (st == STATUS_SUCCESS && SplIrqOk) SplLinkEnable("bring-up");
    else Log("spl os service: interface left disabled (irq %u)", SplIrqOk);
    EdgePa = addr;
    pa.QuadPart = (LONGLONG)addr;
    Edge = (volatile UCHAR *)MmMapIoSpaceEx(pa, EDGE_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = ADV_PAGE;
    Adv = (volatile UCHAR *)MmMapIoSpaceEx(pa, PAGE_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = IPCC_PAGE;
    Ipcc = (volatile UCHAR *)MmMapIoSpaceEx(pa, PAGE_SIZE, PAGE_READWRITE | PAGE_NOCACHE);
    if (!Edge || !Adv || !Ipcc) { Log("mapping failed: edge %p adv %p ipcc %p", Edge, Adv, Ipcc); PsTerminateSystemThread(STATUS_SUCCESS); }
    Log("cfg: tx tail %lu head %lu size %lu, rx tail %lu head %lu size %lu", RdU32(&Cfg()->TxTail), RdU32(&Cfg()->TxHead),
        RdU32(&Cfg()->TxFifoSize), RdU32(&Cfg()->RxTail), RdU32(&Cfg()->RxHead), RdU32(&Cfg()->RxFifoSize));
    Crumb("bring-up: glink pump");
    Pump(NULL);                                               // runs until the reboot; ends the thread
}

NTSTATUS DriverEntry(PDRIVER_OBJECT obj, PUNICODE_STRING path)
{
    UNICODE_STRING name;
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK io;
    NTSTATUS st;
    obj->DriverUnload = NULL;                                 // PnP root device with a live SPU link: stays until the reboot
    obj->DriverExtension->AddDevice = SplAddDevice;
    KeInitializeEvent(&StopEvent, NotificationEvent, FALSE);
    KeInitializeMutex(&LogLock, 0);
    RtlInitUnicodeString(&name, L"\\??\\C:\\data\\q2qspss.log");
    InitializeObjectAttributes(&oa, &name, OBJ_KERNEL_HANDLE | OBJ_CASE_INSENSITIVE, NULL, NULL);
    st = ZwCreateFile(&LogFile, FILE_APPEND_DATA | SYNCHRONIZE, &oa, &io, NULL, FILE_ATTRIBUTE_NORMAL, FILE_SHARE_READ,
                      FILE_OPEN_IF, FILE_SYNCHRONOUS_IO_NONALERT | FILE_WRITE_THROUGH, NULL, 0);
    if (!NT_SUCCESS(st)) LogFile = NULL;
    Log("q2qspss sp14 start (PnP root device; NVM READY published to Services\\Q2qSpss\\Boot; GLINK + sec_nvm server, NVM in %ws; SPL listener 0xB000 + IPCC 16:1; keymaster 0x20d buffer)", SN_DIR);
    RtlStringCbCopyUnicodeString(RegPathBuf, sizeof(RegPathBuf), path);
    RtlInitUnicodeString(&RegPath, RegPathBuf);
    CrumbInit(&RegPath);
    Crumb("driver entry: sp13");
    SplSetup(obj);
    return STATUS_SUCCESS;
}

#endif  // Q2Q_HOST_TEST
