/* SPDX-License-Identifier: GPL-2.0-only
 * q2qapr script engine (v2, 2026-12-06): executes a list of steps read from the service key value Parameters\Script
 * (REG_BINARY), so each microphone step (AFE votes and clocks, VA macro registers, AFE port) is a new script, not a new
 * driver. Record: u16 op, u16 flags, u32 len, data[len] padded to 4. Ops:
 *   1 APR   data = u32 wait_ms, u16 save_slot, u16 patch_slot, u32 patch_off, u16 patch2_slot, u16 patch2_off (v5),
 *           APR packet (header + payload).
 *           The packet is sent as is (patch_slot != 0xFFFF: the u32 at patch_off is replaced by Slot[patch_slot]); the
 *           reply is the first received packet with the same token. Recorded: 0x60 token, 0x61 tx result,
 *           0x62 reply opcode (0 = none), 0x63 reply word 0, 0x64 reply word 1. save_slot != 0xFFFF: Slot[] = reply word 0
 *           (the vote handle). Failure = no reply, or APR_BASIC_RSP_RESULT with status != 0.
 *   2 RD    data = u64 phys, u32 count (<= 64 dwords): MMIO read into the "Mmio" blob (u64 phys, u32 count, values).
 *   3 WR    data = u64 phys, u32 value.                4 DELAY data = u32 ms.
 *   5 RMW   data = u64 phys, u32 mask, u32 value.      6 READY data = u32 max_ms (AVCS GET_STATE until 1).
 *   7 SHMEM data = u32 size: contiguous non-cached buffer below 4 GB filled with 0xA5; Slot[6] = PA low, Slot[7] = PA high.
 *   8 SHMDUMP data = u32 offset, u32 bytes (<= 256): copy of the buffer into the "Mmio" blob (tag bit 61).
 *   9 ASMREAD data = u32 count, u32 buf_bytes, u32 wait_ms, u16 handle_slot, u16 rsvd, APR packet ASM_DATA_CMD_READ_V2 (v7):
 *           count reads into the shared buffer (lsw = Slot[6], handle = Slot[handle_slot], token = packet token + i, seq_id = i),
 *           each waits for ASM_DATA_EVENT_READ_DONE_V2; per read 0x80 status/size, 0x81 peak |sample|, 0x82 mean square
 *           (16-bit samples); the PCM goes to \SystemRoot\Temp\q2qapr-capture.pcm (up to 1 MB).
 *  10 SMEM  data = u32 item, u32 bytes (<= 256): READ-ONLY lookup of an item in the SMEM global partition (DT smem 0x80900000,
 *           partition at +0x1000, q2qsmemprobe layout) into the "Mmio" blob (tag bit 60, phys = item number); used for the
 *           subsystem failure reason of the ADSP (item 423, as Linux qcom_q6v5 reads it) after a stall.
 *  11 I2C   data = u8 bus (0 = main s2mpb02 i2c-gpio gpio78 SDA / gpio79 SCL, 1 = sub s2mpb02 gpio76 / gpio77), u8 op (0 read,
 *           1 write + readback, 2 = write + readback saving the old value, 3 = put the saved old value back (only if op 2 saved
 *           one; nothing otherwise)), u8 device address, u8 register, u8 value, 3 pad (v11, ap15): open-drain bit-bang copied from
 *           q2qspen; only when both pads are GPIO function 0 with OE off (else refused); record tag bit 59 (phys = bus << 16 |
 *           addr << 8 | reg, values ok, before, after). Runs in the cleanup too (rails are put back there).
 *   0xFF    CLEANUP marker: steps after it always run.
 *  12 STREAM (q2qmic only, compiled when Q2Q_ENGINE_STREAM is defined; 2026-12-07): continuous ASM capture into the caller's sink
 *           until it asks to stop (DoStream lives in src/q2qmic/q2qmic_apr.c); q2qapr does not define it and is unchanged.
 * Shared memory bookkeeping: a reply 0x100EB (AFE map) marks the buffer mapped, a successful 0x100EC (unmap) unmaps it; the
 * buffer is freed after the channel close only when it is not left mapped in the ADSP.
 * v6: in the cleanup MMIO also runs after a failure when MMIO already worked in this run (the failure came after the
 * clocks, so the codec is switched off before the clocks go).
 * flags bit0 STOP: a failed step skips everything up to the CLEANUP marker. MMIO steps (2, 3, 5) never run after a
 * failure (an LPASS register read without its clock/vote can abort the bus).
 */
#define OP_APR      1
#define OP_RD       2
#define OP_WR       3
#define OP_DELAY    4
#define OP_RMW      5
#define OP_READY    6
#define OP_SHMEM    7
#define OP_SHMDUMP  8
#define OP_ASMREAD  9
#define OP_SMEM     10
#define OP_I2C      11
#define SMEM_GLOBAL 0x80901000u
#define ASM_READ_DONE 0x00010D9Au
#define PCM_MAX     (1024 * 1024)
#define OP_CLEANUP  0xFF
#ifdef Q2Q_ENGINE_STREAM
#define OP_STREAM   12
static BOOLEAN DoStream(const UCHAR *d, ULONG len);
#endif
#define AFE_MAP     0x000100EAu
#define AFE_MAP_RSP 0x000100EBu
#define AFE_UNMAP   0x000100ECu
#define F_STOP      1
#define MAX_SCRIPT  8192
#define MAX_RXI     4096
#define MMIO_BLOB   16384

typedef struct { ULONG Token, Opcode, W0, W1; } RX_INFO;
static RX_INFO RxInfo[MAX_RXI];
static ULONG RxInfoCount;
static UCHAR Script[MAX_SCRIPT];
static ULONG ScriptLen;
static UCHAR TxBuf[16][512];
static ULONG TxBufNext;
static ULONG Slot[8];
static UCHAR MmioBlob[MMIO_BLOB];
static ULONG MmioUsed;
static PUCHAR Shm;
static PHYSICAL_ADDRESS ShmPa;
static ULONG ShmSize, ShmMapped, ShmUnmapped;
static PUCHAR Pcm;
static ULONG PcmUsed;
typedef struct { ULONG Token, Opcode, W[8]; } RX_EVT;
static RX_EVT RxEvt;
static volatile LONG RxEvtToken = -1;

static VOID NoteRx(const UCHAR *ptr, SIZE_T size)
{
    /* called under Lock from CbRx */
    /* v10: READ_DONE is matched before (and independently of) the reply table; ap8-ap10 lost every packet after the 64th */
    if (size >= 20) {
        const APR_HDR *h = (const APR_HDR *)ptr;
        ULONG hl = ((h->HdrField >> 4) & 0xF) * 4;
        if (hl < 20) hl = 20;
        if (h->Opcode == ASM_READ_DONE && (LONG)h->Token == RxEvtToken && size >= hl + 32) {
            RxEvt.Token = h->Token; RxEvt.Opcode = h->Opcode;
            RtlCopyMemory(RxEvt.W, ptr + hl, 32);
        }
        if (RxInfoCount < MAX_RXI) {
            RX_INFO *r = &RxInfo[RxInfoCount++];
            r->Token = h->Token;
            r->Opcode = h->Opcode;
            r->W0 = size >= hl + 4 ? *(const ULONG *)(ptr + hl) : 0;
            r->W1 = size >= hl + 8 ? *(const ULONG *)(ptr + hl + 4) : 0;
        }
    }
}

static BOOLEAN FindReply(ULONG from, ULONG token, RX_INFO *out)
{
    KIRQL irql;
    ULONG i;
    BOOLEAN found = FALSE;
    KeAcquireSpinLock(&Lock, &irql);
    for (i = from; i < RxInfoCount; i++) {
        if (RxInfo[i].Token == token) { *out = RxInfo[i]; found = TRUE; break; }
    }
    KeReleaseSpinLock(&Lock, irql);
    return found;
}

static BOOLEAN ReadScript(PUNICODE_STRING path)
{
    OBJECT_ATTRIBUTES oa;
    UNICODE_STRING sub = RTL_CONSTANT_STRING(L"Parameters");
    UNICODE_STRING val = RTL_CONSTANT_STRING(L"Script");
    HANDLE svc = NULL, par = NULL;
    ULONG got = 0;
    NTSTATUS st;
    static UCHAR info[sizeof(KEY_VALUE_PARTIAL_INFORMATION) + MAX_SCRIPT];
    PKEY_VALUE_PARTIAL_INFORMATION pi = (PKEY_VALUE_PARTIAL_INFORMATION)info;

    ScriptLen = 0;
    InitializeObjectAttributes(&oa, path, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    st = ZwOpenKey(&svc, KEY_READ, &oa);
    if (!NT_SUCCESS(st)) { Put(0x15, (ULONG)st); return FALSE; }
    InitializeObjectAttributes(&oa, &sub, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, svc, NULL);
    st = ZwOpenKey(&par, KEY_READ, &oa);
    ZwClose(svc);
    if (!NT_SUCCESS(st)) { Put(0x15, (ULONG)st); return FALSE; }
    st = ZwQueryValueKey(par, &val, KeyValuePartialInformation, pi, sizeof(info), &got);
    ZwClose(par);
    if (!NT_SUCCESS(st) || pi->Type != REG_BINARY || pi->DataLength > MAX_SCRIPT) { Put(0x15, (ULONG)st); return FALSE; }
    RtlCopyMemory(Script, pi->Data, pi->DataLength);
    ScriptLen = pi->DataLength;
    Put(0x16, ScriptLen);
    return TRUE;
}

static VOID MmioRecord(ULONGLONG phys, ULONG count, const ULONG *vals)
{
    ULONG need = 12 + count * 4;
    if (MmioUsed + need > MMIO_BLOB) return;
    RtlCopyMemory(MmioBlob + MmioUsed, &phys, 8);
    RtlCopyMemory(MmioBlob + MmioUsed + 8, &count, 4);
    RtlCopyMemory(MmioBlob + MmioUsed + 12, vals, count * 4);
    MmioUsed += need;
}

static BOOLEAN DoMmio(USHORT op, const UCHAR *d, ULONG len)
{
    static ULONG vals[64];
    ULONGLONG phys;
    PHYSICAL_ADDRESS pa;
    volatile ULONG *va;
    ULONG count = 1, i, size;

    if (len < 12) return FALSE;
    RtlCopyMemory(&phys, d, 8);
    if (phys & 3) return FALSE;
    if (op == OP_RD) { RtlCopyMemory(&count, d + 8, 4); if (count == 0 || count > 64) return FALSE; }
    if (op == OP_RMW && len < 16) return FALSE;
    size = count * 4;
    pa.QuadPart = (LONGLONG)phys;
    va = (volatile ULONG *)MmMapIoSpaceEx(pa, size, PAGE_READWRITE | PAGE_NOCACHE);
    if (!va) return FALSE;
    if (op == OP_RD) {
        for (i = 0; i < count; i++) vals[i] = READ_REGISTER_ULONG((PULONG)(va + i));
        MmioRecord(phys, count, vals);
    } else if (op == OP_WR) {
        ULONG v;
        RtlCopyMemory(&v, d + 8, 4);
        WRITE_REGISTER_ULONG((PULONG)va, v);
        vals[0] = READ_REGISTER_ULONG((PULONG)va);
        MmioRecord(phys | 0x8000000000000000ull, 1, vals);   /* bit 63: write + readback */
    } else {
        ULONG m, v, old;
        RtlCopyMemory(&m, d + 8, 4);
        RtlCopyMemory(&v, d + 12, 4);
        old = READ_REGISTER_ULONG((PULONG)va);
        WRITE_REGISTER_ULONG((PULONG)va, (old & ~m) | (v & m));
        vals[0] = old;
        vals[1] = READ_REGISTER_ULONG((PULONG)va);
        MmioRecord(phys | 0x4000000000000000ull, 2, vals);   /* bit 62: rmw old + readback */
    }
    MmUnmapIoSpace((PVOID)va, size);
    return TRUE;
}

/* ---- v11 (ap15): bit-bang I2C to the s2mpb02 PMICs (same open-drain scheme as q2qspen 0.1.0) ---- */
typedef struct { volatile ULONG *Sda, *Scl; } I2C_BUS;
static SHORT I2cSaved[2][64];   /* op 2 old values (+1; 0 = none), per bus and register < 64 */
#define I2C_OE 0x200u
#define I2C_HALF 2
static VOID I2cLine(volatile ULONG *cfg, BOOLEAN high)
{
    if (high) WRITE_REGISTER_ULONG((PULONG)cfg, 0);
    else { WRITE_REGISTER_ULONG((PULONG)(cfg + 1), 0); WRITE_REGISTER_ULONG((PULONG)cfg, I2C_OE); }
}
static BOOLEAN I2cGet(volatile ULONG *cfg) { return (READ_REGISTER_ULONG((PULONG)(cfg + 1)) & 1) != 0; }
static VOID I2cSclHigh(const I2C_BUS *b)
{
    ULONG w;
    I2cLine(b->Scl, TRUE);
    for (w = 0; w < 1000 && !I2cGet(b->Scl); w++) KeStallExecutionProcessor(1);
    KeStallExecutionProcessor(I2C_HALF);
}
static VOID I2cStart(const I2C_BUS *b)
{
    I2cLine(b->Sda, TRUE); KeStallExecutionProcessor(I2C_HALF); I2cSclHigh(b);
    I2cLine(b->Sda, FALSE); KeStallExecutionProcessor(I2C_HALF); I2cLine(b->Scl, FALSE); KeStallExecutionProcessor(I2C_HALF);
}
static VOID I2cStop(const I2C_BUS *b)
{
    I2cLine(b->Sda, FALSE); KeStallExecutionProcessor(I2C_HALF); I2cSclHigh(b); I2cLine(b->Sda, TRUE); KeStallExecutionProcessor(I2C_HALF);
}
static BOOLEAN I2cWriteByte(const I2C_BUS *b, UCHAR v)
{
    LONG bit;
    BOOLEAN ack;
    for (bit = 7; bit >= 0; bit--) {
        I2cLine(b->Sda, ((v >> bit) & 1) != 0); KeStallExecutionProcessor(I2C_HALF); I2cSclHigh(b); I2cLine(b->Scl, FALSE);
    }
    I2cLine(b->Sda, TRUE); KeStallExecutionProcessor(I2C_HALF); I2cSclHigh(b);
    ack = !I2cGet(b->Sda);
    I2cLine(b->Scl, FALSE); KeStallExecutionProcessor(I2C_HALF);
    return ack;
}
static UCHAR I2cReadByte(const I2C_BUS *b)
{
    LONG bit;
    UCHAR v = 0;
    I2cLine(b->Sda, TRUE);
    for (bit = 7; bit >= 0; bit--) {
        KeStallExecutionProcessor(I2C_HALF); I2cSclHigh(b); v = (UCHAR)((v << 1) | (I2cGet(b->Sda) ? 1 : 0)); I2cLine(b->Scl, FALSE);
    }
    I2cLine(b->Sda, TRUE); KeStallExecutionProcessor(I2C_HALF); I2cSclHigh(b); I2cLine(b->Scl, FALSE);   /* NACK */
    KeStallExecutionProcessor(I2C_HALF);
    return v;
}
static BOOLEAN I2cIdle(const I2C_BUS *b)
{
    ULONG k;
    I2cLine(b->Sda, TRUE); I2cLine(b->Scl, TRUE); KeStallExecutionProcessor(I2C_HALF * 4);
    for (k = 0; k < 9 && !I2cGet(b->Sda); k++) { I2cLine(b->Scl, FALSE); KeStallExecutionProcessor(I2C_HALF); I2cSclHigh(b); }
    I2cStop(b);
    return I2cGet(b->Sda) && I2cGet(b->Scl);
}
static BOOLEAN I2cReadReg(const I2C_BUS *b, UCHAR addr, UCHAR reg, UCHAR *v)
{
    I2cStart(b);
    if (!I2cWriteByte(b, (UCHAR)(addr << 1)) || !I2cWriteByte(b, reg)) { I2cStop(b); return FALSE; }
    I2cStart(b);
    if (!I2cWriteByte(b, (UCHAR)((addr << 1) | 1))) { I2cStop(b); return FALSE; }
    *v = I2cReadByte(b);
    I2cStop(b);
    return TRUE;
}
static BOOLEAN DoI2c(const UCHAR *d, ULONG len)
{
    static const ULONG pins[2][2] = { { 78, 79 }, { 76, 77 } };
    PHYSICAL_ADDRESS pa;
    I2C_BUS b;
    ULONG vals[3] = { 0, 0xFFFF, 0xFFFF }, cs, cc, t;
    UCHAR bus, op, addr, reg, val, v = 0;
    BOOLEAN ok = FALSE;
    if (len < 5) return FALSE;
    bus = d[0]; op = d[1]; addr = d[2]; reg = d[3]; val = d[4];
    if (bus > 1) return FALSE;
    pa.QuadPart = 0x0F100000LL + 0x1000LL * pins[bus][0];
    b.Sda = (volatile ULONG *)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
    pa.QuadPart = 0x0F100000LL + 0x1000LL * pins[bus][1];
    b.Scl = (volatile ULONG *)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
    if (b.Sda && b.Scl) {
        cs = READ_REGISTER_ULONG((PULONG)b.Sda); cc = READ_REGISTER_ULONG((PULONG)b.Scl);
        if (((cs | cc) & (I2C_OE | 0x3C)) == 0 && I2cIdle(&b)) {      /* GPIO function 0, not driven: nobody else owns the bus */
            if (I2cReadReg(&b, addr, reg, &v)) {
                vals[1] = v; ok = TRUE;
                if (op == 3) {
                    if (reg < 64 && I2cSaved[bus][reg]) { val = (UCHAR)(I2cSaved[bus][reg] - 1); I2cSaved[bus][reg] = 0; op = 1; }
                    else vals[0] = 0x200;
                }
                if (op == 2) {
                    if (reg >= 64) op = 0xFF; else { if (!I2cSaved[bus][reg]) I2cSaved[bus][reg] = (SHORT)(v + 1); op = 1; }
                }
                if (op == 0xFF) ok = FALSE;
                if (op == 1) {
                    ok = FALSE;
                    for (t = 0; t < 3 && !ok; t++) {
                        I2cStart(&b);
                        if (I2cWriteByte(&b, (UCHAR)(addr << 1)) && I2cWriteByte(&b, reg) && I2cWriteByte(&b, val)) {
                            I2cStop(&b);
                            if (I2cReadReg(&b, addr, reg, &v)) { vals[2] = v; ok = (v == val); }
                        } else I2cStop(&b);
                    }
                }
            }
            WRITE_REGISTER_ULONG((PULONG)b.Sda, cs); WRITE_REGISTER_ULONG((PULONG)b.Scl, cc);
        } else vals[0] = 0x100 | ((cs | cc) & 0xFF);
    }
    if (b.Sda) MmUnmapIoSpace((PVOID)b.Sda, 8);
    if (b.Scl) MmUnmapIoSpace((PVOID)b.Scl, 8);
    if (ok) vals[0] |= 1;
    MmioRecord(0x0800000000000000ull | ((ULONGLONG)bus << 16) | ((ULONGLONG)addr << 8) | reg, 3, vals);
    return ok;
}

static BOOLEAN DoApr(const UCHAR *d, ULONG len)
{
    ULONG wait_ms, patch_off, from, waited = 0, plen;
    USHORT save_slot, patch_slot, patch2_slot, patch2_off;
    UCHAR *pkt;
    APR_HDR *h;
    RX_INFO r;
    LONG tx = -1;
    ULONG attempt;

    if (len < 16 + sizeof(APR_HDR) || len - 16 > sizeof(TxBuf[0])) return FALSE;
    RtlCopyMemory(&wait_ms, d, 4);
    RtlCopyMemory(&save_slot, d + 4, 2);
    RtlCopyMemory(&patch_slot, d + 6, 2);
    RtlCopyMemory(&patch_off, d + 8, 4);
    RtlCopyMemory(&patch2_slot, d + 12, 2);
    RtlCopyMemory(&patch2_off, d + 14, 2);
    plen = len - 16;
    pkt = TxBuf[TxBufNext++ & 15];
    RtlCopyMemory(pkt, d + 16, plen);
    h = (APR_HDR *)pkt;
    if (h->PktSize != plen) { Put(0x6F, plen); return FALSE; }
    if (patch_slot < 8 && patch_off + 4 <= plen) RtlCopyMemory(pkt + patch_off, &Slot[patch_slot], 4);
    if (patch2_slot < 8 && (ULONG)patch2_off + 4 <= plen) RtlCopyMemory(pkt + patch2_off, &Slot[patch2_slot], 4);
    if ((h->Opcode == AFE_MAP || h->Opcode == AFE_UNMAP) && !Shm) { Put(0x6D, h->Opcode); return FALSE; }
    from = RxInfoCount;
    KeClearEvent(&EvRx);
    for (attempt = 0; attempt < 3; attempt++) {
        tx = ((GLINK_TX)If.Fn[4])(Handle, (PVOID)(ULONG_PTR)h->Token, pkt, plen, GLINK_TX_REQ_INTENT);
        if (tx == 0) break;
        SleepMs(100);
    }
    Put(0x60, h->Token);
    Put(0x61, (ULONG)tx);
    if (tx != 0) return FALSE;
    RtlZeroMemory(&r, sizeof(r));
    while (!FindReply(from, h->Token, &r) && waited < wait_ms) {
        KeClearEvent(&EvRx);
        if (FindReply(from, h->Token, &r)) break;
        WaitMs(&EvRx, 50);
        waited += 50;
    }
    Put(0x62, r.Opcode);
    Put(0x63, r.W0);
    Put(0x64, r.W1);
    if (r.Opcode == 0) return FALSE;
    if ((save_slot & 0xFF) < 8) Slot[save_slot & 0xFF] = (save_slot & 0x100) ? r.W1 : r.W0;   /* v7: 0x100 = reply word 1 */
    if (r.Opcode == AFE_MAP_RSP) ShmMapped = 1;
    if (r.Opcode == APR_BASIC_RSP && r.W1 != 0) return FALSE;
    if (h->Opcode == AFE_UNMAP && r.Opcode == APR_BASIC_RSP) ShmUnmapped = 1;
    return TRUE;
}

static BOOLEAN DoShmem(const UCHAR *d, ULONG len)
{
    PHYSICAL_ADDRESS lo, hi, bd;
    ULONG size;
    if (len < 4 || Shm) return FALSE;
    RtlCopyMemory(&size, d, 4);
    if (size == 0 || size > 0x100000 || (size & 0xFFF)) return FALSE;
    lo.QuadPart = 0; hi.QuadPart = 0xFFFFFFFF; bd.QuadPart = 0;
    Shm = (PUCHAR)MmAllocateContiguousMemorySpecifyCache(size, lo, hi, bd, MmNonCached);
    if (!Shm) return FALSE;
    RtlFillMemory(Shm, size, 0xA5);
    KeMemoryBarrier();
    ShmPa = MmGetPhysicalAddress(Shm);
    ShmSize = size;
    Slot[6] = ShmPa.LowPart;
    Slot[7] = (ULONG)ShmPa.HighPart;
    Put(0x70, ShmPa.LowPart);
    Put(0x71, (ULONG)ShmPa.HighPart);
    Put(0x72, size);
    return TRUE;
}

static BOOLEAN DoShmDump(const UCHAR *d, ULONG len)
{
    ULONG off, n;
    if (len < 8 || !Shm) return FALSE;
    RtlCopyMemory(&off, d, 4);
    RtlCopyMemory(&n, d + 4, 4);
    if (n == 0 || n > 256 || (n & 3) || off > ShmSize || n > ShmSize - off) return FALSE;
    KeMemoryBarrier();
    MmioRecord(((ULONGLONG)ShmPa.QuadPart + off) | 0x2000000000000000ull, n / 4, (const ULONG *)(Shm + off));
    return TRUE;
}

static BOOLEAN DoAsmRead(const UCHAR *d, ULONG len)
{
    ULONG count, bytes, wait_ms, i, plen, ok = 0;
    USHORT hslot;
    UCHAR *pkt;
    APR_HDR *h;
    if (len < 16 + sizeof(APR_HDR) + 20 || !Shm) return FALSE;
    RtlCopyMemory(&count, d, 4);
    RtlCopyMemory(&bytes, d + 4, 4);
    RtlCopyMemory(&wait_ms, d + 8, 4);
    RtlCopyMemory(&hslot, d + 12, 2);
    plen = len - 16;
    if (count > 2000 || bytes == 0 || bytes > ShmSize || (bytes & 1) || hslot >= 8 || plen > sizeof(TxBuf[0])) return FALSE;
    if (!Pcm) { Pcm = (PUCHAR)ExAllocatePool2(POOL_FLAG_NON_PAGED, PCM_MAX, 'rpaQ'); PcmUsed = 0; }
    for (i = 0; i < count; i++) {
        ULONG waited = 0, k, n, frame, offs, peak = 0;
        ULONGLONG sq = 0;
        LONG tx;
        pkt = TxBuf[TxBufNext++ & 15];
        RtlCopyMemory(pkt, d + 16, plen);
        h = (APR_HDR *)pkt;
        h->Token += i;
        RtlCopyMemory(pkt + 20, &Slot[6], 4);          /* buf_addr_lsw (msw from the template) */
        RtlCopyMemory(pkt + 28, &Slot[hslot], 4);      /* mem_map_handle */
        RtlCopyMemory(pkt + 32, &bytes, 4);            /* buf_size */
        RtlCopyMemory(pkt + 36, &i, 4);                /* seq_id */
        RtlFillMemory(Shm, bytes, 0xA5);
        KeMemoryBarrier();
        RxEvt.Token = 0;
        RxEvtToken = (LONG)h->Token;
        KeClearEvent(&EvRx);
        tx = ((GLINK_TX)If.Fn[4])(Handle, (PVOID)(ULONG_PTR)h->Token, pkt, plen, GLINK_TX_REQ_INTENT);
        if (tx != 0) { Put(0x83, (ULONG)tx); break; }
        while (RxEvt.Token != h->Token && waited < wait_ms) { WaitMs(&EvRx, 5); KeClearEvent(&EvRx); waited += 5; }
        if (RxEvt.Token != h->Token) { Put(0x84, i); break; }
        /* read done: status W[0], buf lsw W[1], msw W[2], handle W[3], enc_framesize W[4], offset W[5] */
        frame = RxEvt.W[4];
        offs = RxEvt.W[5];
        if (RxEvt.W[0] != 0 || frame > bytes || offs > bytes - frame) { Put(0x80, 0x80000000u | RxEvt.W[0]); Put(0x85, frame); continue; }
        KeMemoryBarrier();
        n = frame / 2;
        for (k = 0; k < n; k++) {
            LONG v = ((const SHORT *)(Shm + offs))[k];
            ULONG a = (ULONG)(v < 0 ? -v : v);
            if (a > peak) peak = a;
            sq += (ULONGLONG)(v * v);
        }
        Put(0x80, frame);
        Put(0x81, peak);
        Put(0x82, n ? (ULONG)(sq / n) : 0);
        if (Pcm && PcmUsed + frame <= PCM_MAX) { RtlCopyMemory(Pcm + PcmUsed, Shm + offs, frame); PcmUsed += frame; }
        if (i < 2) MmioRecord(((ULONGLONG)ShmPa.QuadPart + offs) | 0x2000000000000000ull, 16, (const ULONG *)(Shm + offs));
        ok++;
    }
    RxEvtToken = -1;
    Put(0x86, ok);
    return ok == count;
}

static VOID SavePcm(VOID)
{
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\SystemRoot\\Temp\\q2qapr-capture.pcm");
    OBJECT_ATTRIBUTES oa;
    IO_STATUS_BLOCK iosb;
    HANDLE f = NULL;
    NTSTATUS st;
    if (!Pcm) return;
    if (PcmUsed) {
        InitializeObjectAttributes(&oa, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
        st = ZwCreateFile(&f, GENERIC_WRITE | SYNCHRONIZE, &oa, &iosb, NULL, FILE_ATTRIBUTE_NORMAL, 0, FILE_OVERWRITE_IF,
                          FILE_SYNCHRONOUS_IO_NONALERT | FILE_NON_DIRECTORY_FILE, NULL, 0);
        if (NT_SUCCESS(st)) { st = ZwWriteFile(f, NULL, NULL, NULL, &iosb, Pcm, PcmUsed, NULL, NULL); ZwClose(f); }
        Put(0x87, (ULONG)st);
        Put(0x88, PcmUsed);
    }
    ExFreePoolWithTag(Pcm, 'rpaQ');
    Pcm = NULL;
}

static BOOLEAN DoSmem(const UCHAR *d, ULONG len)
{
    static ULONG out[64];
    PHYSICAL_ADDRESS pa;
    volatile UCHAR *hdr;
    volatile UCHAR *p;
    ULONG item, want, size, freeu, off, found = 0;
    if (len < 8) return FALSE;
    RtlCopyMemory(&item, d, 4);
    RtlCopyMemory(&want, d + 4, 4);
    if (want == 0 || want > 256) return FALSE;
    pa.QuadPart = SMEM_GLOBAL;
    hdr = (volatile UCHAR *)MmMapIoSpaceEx(pa, 0x20, PAGE_READONLY | PAGE_NOCACHE);
    if (!hdr) return FALSE;
    if (hdr[0] != '$' || hdr[1] != 'P' || hdr[2] != 'R' || hdr[3] != 'T') { Put(0x90, *(volatile ULONG *)hdr); MmUnmapIoSpace((PVOID)hdr, 0x20); return FALSE; }
    size = *(volatile ULONG *)(hdr + 8);
    freeu = *(volatile ULONG *)(hdr + 12);
    MmUnmapIoSpace((PVOID)hdr, 0x20);
    Put(0x91, size);
    Put(0x92, freeu);
    if (size < 0x40 || size > 0x200000 || freeu > size) return FALSE;
    p = (volatile UCHAR *)MmMapIoSpaceEx(pa, size, PAGE_READONLY | PAGE_NOCACHE);
    if (!p) return FALSE;
    for (off = 0x20; off + 16 <= freeu; ) {
        USHORT canary = *(volatile USHORT *)(p + off), it = *(volatile USHORT *)(p + off + 2), padh = *(volatile USHORT *)(p + off + 10);
        ULONG sz = *(volatile ULONG *)(p + off + 4), n, k;
        if (canary != 0xA5A5) { Put(0x93, off); break; }
        if (it == item) {
            n = sz < want ? sz : want;
            if (off + 16 + padh + n > size) break;
            RtlZeroMemory(out, sizeof(out));
            for (k = 0; k < n; k++) ((UCHAR *)out)[k] = p[off + 16 + padh + k];
            MmioRecord((ULONGLONG)item | 0x1000000000000000ull, (n + 3) / 4, out);
            Put(0x94, sz);
            found = 1;
            break;
        }
        if (sz > size) break;
        off += 16 + padh + sz;
    }
    MmUnmapIoSpace((PVOID)p, size);
    Put(0x95, (item << 8) | found);
    return found != 0;
}

static VOID ShmRelease(BOOLEAN closed)
{
    Put(0x73, (ShmMapped << 8) | ShmUnmapped);
    if (Shm && closed && (!ShmMapped || ShmUnmapped)) { MmFreeContiguousMemorySpecifyCache(Shm, ShmSize, MmNonCached); Shm = NULL; }
    else if (Shm) Put(0x74, 1);   /* left allocated on purpose: the ADSP may still own a mapping of it */
}

static BOOLEAN DoReady(const UCHAR *d, ULONG len)
{
    ULONG max_ms = 8000, t;
    if (len >= 4) RtlCopyMemory(&max_ms, d, 4);
    for (t = 0; t <= max_ms; t += 1000) {
        KeClearEvent(&EvRx);
        SendCore(AVCS_GET_STATE, 0x100 + t / 1000);
        WaitMs(&EvRx, 1000);
        SleepMs(50);
        if (StateReady && LastState == 1) return TRUE;
    }
    return FALSE;
}

static ULONG RunScript(VOID)
{
    ULONG off = 0, idx = 0, failed = 0, mmioDone = 0;
    while (off + 8 <= ScriptLen) {
        USHORT op, flags;
        ULONG len;
        BOOLEAN ok = TRUE;
        RtlCopyMemory(&op, Script + off, 2);
        RtlCopyMemory(&flags, Script + off + 2, 2);
        RtlCopyMemory(&len, Script + off + 4, 4);
        if (len > ScriptLen - off - 8) { Put(0x6E, off); break; }
        if (op == OP_CLEANUP) {
            Put(0x65, idx);
            off += 8 + ((len + 3) & ~3u);
            idx++;
            /* from here on every step runs, but MMIO only when nothing failed */
            while (off + 8 <= ScriptLen) {
                RtlCopyMemory(&op, Script + off, 2);
                RtlCopyMemory(&len, Script + off + 4, 4);
                if (len > ScriptLen - off - 8) break;
                Put(0x66, (idx << 16) | op);
                if (op == OP_APR) ok = DoApr(Script + off + 8, len);
                else if (op == OP_DELAY && len >= 4) { ULONG ms; RtlCopyMemory(&ms, Script + off + 8, 4); SleepMs(ms); }
                else if ((op == OP_RD || op == OP_WR || op == OP_RMW) && (!failed || mmioDone)) ok = DoMmio(op, Script + off + 8, len);
                else if (op == OP_SHMDUMP) ok = DoShmDump(Script + off + 8, len);
                else if (op == OP_SMEM) ok = DoSmem(Script + off + 8, len);
                else if (op == OP_I2C) ok = DoI2c(Script + off + 8, len);
                Put(0x67, ok);
                off += 8 + ((len + 3) & ~3u);
                idx++;
            }
            break;
        }
        if (!failed) {
            Put(0x66, (idx << 16) | op);
            switch (op) {
            case OP_APR: ok = DoApr(Script + off + 8, len); break;
            case OP_RD: case OP_WR: case OP_RMW: ok = DoMmio(op, Script + off + 8, len); if (ok) mmioDone = 1; break;
            case OP_DELAY: if (len >= 4) { ULONG ms; RtlCopyMemory(&ms, Script + off + 8, 4); SleepMs(ms > 5000 ? 5000 : ms); } break;
            case OP_READY: ok = DoReady(Script + off + 8, len); break;
            case OP_SHMEM: ok = DoShmem(Script + off + 8, len); break;
            case OP_SHMDUMP: ok = DoShmDump(Script + off + 8, len); break;
            case OP_ASMREAD: ok = DoAsmRead(Script + off + 8, len); break;
            case OP_SMEM: ok = DoSmem(Script + off + 8, len); break;
            case OP_I2C: ok = DoI2c(Script + off + 8, len); break;
#ifdef Q2Q_ENGINE_STREAM
            case OP_STREAM: ok = DoStream(Script + off + 8, len); break;
#endif
            default: ok = FALSE; break;
            }
            Put(0x67, ok);
            if (!ok && (flags & F_STOP)) failed = idx + 1;
        }
        off += 8 + ((len + 3) & ~3u);
        idx++;
    }
    Put(0x68, failed);
    return failed;
}
