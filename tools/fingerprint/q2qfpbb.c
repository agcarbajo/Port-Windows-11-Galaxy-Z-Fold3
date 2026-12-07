/* SPDX-License-Identifier: GPL-2.0-only
 * q2qfpbb (2026-12-07, fingerprint, path A): one-shot diagnostic. Question: can Windows reach the Goodix GW36T1 side
 * fingerprint sensor without TrustZone, by bit-banging SPI on the pads of QUP SE12 (gpio52 MISO, 53 MOSI, 54 CLK, 55 CS0;
 * the TZ app securefp uses qup_l0..l3[12]), with the rails and reset of the Samsung kernel driver (drivers/fingerprint,
 * GPL-2.0): VDD_BTP_3P3 = main s2mpb02 (i2c-gpio gpio78 SDA / gpio79 SCL, 0x59) LDO16 at 3.3 V (0x6C), reset gpio39, IRQ gpio38.
 * Sequence (gw3x_hw_power_enable + gw3x_type_check): LDO16 on, 11 ms, reset high, 5 ms, reset low 3 ms / high, 50 ms;
 * read 4 bytes at 0x0000 = F0 00 00 (CS high) then F1 + 4 bytes; GW36T1 = 0x002507 (0x004a0f when shifted by one bit).
 * Read twice with MISO pulled down and twice pulled up (a floating MISO reads the pull). Everything restored at the end:
 * pad configurations, reset low, LDO16 back to its original value.
 * Breadcrumbs: the NON-volatile value Services\Q2qFpBb\Step is written and flushed before each risky step (a pad page
 * protected by TZ may fault); results in the VOLATILE key Services\Q2qFpBb\Dump "Regs" (id, value) pairs.
 */
#include <ntddk.h>

#define TLMM_PAGE(pin)   (0x0F100000u + 0x1000u * (pin))
#define CFG_OE           0x200u
#define CFG_FUNC(c)      (((c) >> 2) & 0xFu)
#define IO_IN            1u
#define IO_OUT           2u
#define PULL_DOWN        1u
#define PULL_UP          3u
#define DRV_6MA          (2u << 6)
#define SUB_PMIC         0x59
#define REG_ID           0x1D
#define REG_L16          0x2D
#define LDO_EN           0x80
#define L16_3V3          0x6C

enum { P_IRQ, P_RST, P_MISO, P_MOSI, P_CLK, P_CS, P_SDA, P_SCL, NPIN };
static const ULONG Pins[NPIN] = { 38, 39, 52, 53, 54, 55, 78, 79 };

enum { R_OK = 0, R_MAP = 1, R_GATE = 2, R_PMIC_STUCK = 3, R_PMIC_NACK = 4, R_PMIC_CHIP = 5, R_PMIC_READBACK = 6, R_NO_ID = 7 };

typedef struct {
    volatile ULONG *Sda, *Scl;
    ULONG Released;
} Q2Q_BUS;

static ULONG Pairs[2 * 128];
static ULONG PairCount;
static volatile ULONG *Pin[NPIN];
static ULONG HalfUs = 2;

static VOID Put(ULONG id, ULONG value)
{
    if (PairCount < 128) {
        Pairs[PairCount * 2] = id;
        Pairs[PairCount * 2 + 1] = value;
        PairCount++;
    }
}

static VOID Step(ULONG step)
{
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qFpBb");
    UNICODE_STRING value = RTL_CONSTANT_STRING(L"Step");
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    if (NT_SUCCESS(ZwOpenKey(&key, KEY_SET_VALUE, &attributes))) {
        ZwSetValueKey(key, &value, 0, REG_DWORD, &step, sizeof(step));
        ZwFlushKey(key);
        ZwClose(key);
    }
}

static VOID SleepMs(ULONG ms)
{
    LARGE_INTEGER t;
    t.QuadPart = -(LONGLONG)ms * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

static ULONG Cfg(ULONG p) { return READ_REGISTER_ULONG((PULONG)Pin[p]); }
static ULONG Io(ULONG p) { return READ_REGISTER_ULONG((PULONG)(Pin[p] + 1)); }
static VOID SetCfg(ULONG p, ULONG v) { WRITE_REGISTER_ULONG((PULONG)Pin[p], v); }
static VOID Out(ULONG p, BOOLEAN high) { WRITE_REGISTER_ULONG((PULONG)(Pin[p] + 1), high ? IO_OUT : 0); }
static BOOLEAN In(ULONG p) { return (Io(p) & IO_IN) != 0; }

/* ---- I2C bit-bang on the main s2mpb02 bus (same code as q2qcovbb / q2qspen) ---- */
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
    ULONG wait;
    Line(b, b->Scl, TRUE);
    for (wait = 0; wait < 1000 && !Get(b->Scl); wait++) KeStallExecutionProcessor(1);
    KeStallExecutionProcessor(5);
    return Get(b->Scl);
}

static VOID Start(const Q2Q_BUS *b)
{
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5);
    SclHigh(b);
    Line(b, b->Sda, FALSE); KeStallExecutionProcessor(5);
    Line(b, b->Scl, FALSE); KeStallExecutionProcessor(5);
}

static VOID Stop(const Q2Q_BUS *b)
{
    Line(b, b->Sda, FALSE); KeStallExecutionProcessor(5);
    SclHigh(b);
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5);
}

static BOOLEAN WriteByte(const Q2Q_BUS *b, UCHAR value)
{
    LONG bit;
    BOOLEAN ack;
    for (bit = 7; bit >= 0; bit--) {
        Line(b, b->Sda, ((value >> bit) & 1) != 0);
        KeStallExecutionProcessor(5);
        SclHigh(b);
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5);
    SclHigh(b);
    ack = !Get(b->Sda);
    Line(b, b->Scl, FALSE); KeStallExecutionProcessor(5);
    return ack;
}

static UCHAR ReadByte(const Q2Q_BUS *b, BOOLEAN ack)
{
    LONG bit;
    UCHAR value = 0;
    Line(b, b->Sda, TRUE);
    for (bit = 7; bit >= 0; bit--) {
        KeStallExecutionProcessor(5);
        SclHigh(b);
        value = (UCHAR)((value << 1) | (Get(b->Sda) ? 1 : 0));
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, !ack); KeStallExecutionProcessor(5);
    SclHigh(b);
    Line(b, b->Scl, FALSE);
    Line(b, b->Sda, TRUE); KeStallExecutionProcessor(5);
    return value;
}

static BOOLEAN BusIdle(const Q2Q_BUS *b)
{
    ULONG clock;
    Line(b, b->Sda, TRUE);
    Line(b, b->Scl, TRUE);
    KeStallExecutionProcessor(20);
    for (clock = 0; clock < 9 && !Get(b->Sda); clock++) {
        Line(b, b->Scl, FALSE); KeStallExecutionProcessor(5);
        SclHigh(b);
    }
    Stop(b);
    return Get(b->Sda) && Get(b->Scl);
}

static BOOLEAN ReadReg(const Q2Q_BUS *b, UCHAR reg, UCHAR *value)
{
    Start(b);
    if (!WriteByte(b, (UCHAR)(SUB_PMIC << 1)) || !WriteByte(b, reg)) { Stop(b); return FALSE; }
    Start(b);
    if (!WriteByte(b, (UCHAR)((SUB_PMIC << 1) | 1))) { Stop(b); return FALSE; }
    *value = ReadByte(b, FALSE);
    Stop(b);
    return TRUE;
}

static BOOLEAN WriteReg(const Q2Q_BUS *b, UCHAR reg, UCHAR value)
{
    BOOLEAN ok;
    UCHAR v = 0;
    Start(b);
    ok = WriteByte(b, (UCHAR)(SUB_PMIC << 1)) && WriteByte(b, reg) && WriteByte(b, value);
    Stop(b);
    return ok && ReadReg(b, reg, &v) && v == value;
}

/* ---- SPI mode 0 bit-bang (CPOL 0, CPHA 0: data valid on the rising edge), MSB first ---- */
static UCHAR SpiByte(UCHAR tx)
{
    LONG bit;
    UCHAR rx = 0;
    for (bit = 7; bit >= 0; bit--) {
        Out(P_MOSI, ((tx >> bit) & 1) != 0);
        KeStallExecutionProcessor(HalfUs);
        Out(P_CLK, TRUE);
        rx = (UCHAR)((rx << 1) | (In(P_MISO) ? 1 : 0));
        KeStallExecutionProcessor(HalfUs);
        Out(P_CLK, FALSE);
    }
    return rx;
}

static VOID SpiXfer(const UCHAR *tx, UCHAR *rx, ULONG len)
{
    ULONG i;
    Out(P_CS, FALSE);
    KeStallExecutionProcessor(5);
    for (i = 0; i < len; i++) {
        UCHAR r = SpiByte(tx ? tx[i] : 0);
        if (rx) rx[i] = r;
    }
    KeStallExecutionProcessor(5);
    Out(P_CS, TRUE);
    KeStallExecutionProcessor(10);
}

/* gw3x_spi_read_bytes: F0 addr_hi addr_lo, then F1 + len bytes */
static VOID GfRead(USHORT addr, UCHAR *out, ULONG len)
{
    static UCHAR tx[3], buf[1 + 16], txr[1 + 16];   /* static: no /GS cookie in this leaf */
    ULONG i;
    tx[0] = 0xF0; tx[1] = (UCHAR)(addr >> 8); tx[2] = (UCHAR)addr;
    SpiXfer(tx, NULL, 3);
    RtlZeroMemory(txr, sizeof(txr));
    txr[0] = 0xF1;
    if (len > 16) len = 16;
    SpiXfer(txr, buf, len + 1);
    for (i = 0; i < len; i++) out[i] = buf[1 + i];
}

static ULONG IrqSamples(ULONG ms)
{
    ULONG i, mask = 0;
    for (i = 0; i < ms && i < 32; i++) {
        if (In(P_IRQ)) mask |= 1u << i;
        SleepMs(1);
    }
    return mask;
}

static ULONG Run(VOID)
{
    ULONG saved[NPIN], i, result, k;
    UCHAR chip = 0, l16 = 0, v = 0;
    BOOLEAN ldoSet = FALSE;
    Q2Q_BUS b;

    Step(10);
    saved[P_IRQ] = Cfg(P_IRQ); saved[P_RST] = Cfg(P_RST);
    Put(0x10, saved[P_IRQ]); Put(0x11, Io(P_IRQ)); Put(0x12, saved[P_RST]); Put(0x13, Io(P_RST));
    Step(11);   /* the SE12 pads: a TZ-protected page would fault here */
    for (i = P_MISO; i <= P_CS; i++) { saved[i] = Cfg(i); Put(0x10 + 2 * i, saved[i]); Put(0x11 + 2 * i, Io(i)); }
    Step(12);
    saved[P_SDA] = Cfg(P_SDA); saved[P_SCL] = Cfg(P_SCL);
    Put(0x1C, saved[P_SDA]); Put(0x1D, saved[P_SCL]);

    /* gate: PMIC pads plain inputs; SE12 pads GPIO or qup12 (function 1) and not driven */
    if (CFG_FUNC(saved[P_SDA]) != 0 || CFG_FUNC(saved[P_SCL]) != 0) return R_GATE;
    for (i = P_MISO; i <= P_CS; i++) if (CFG_FUNC(saved[i]) > 1) return R_GATE;

    b.Sda = Pin[P_SDA]; b.Scl = Pin[P_SCL]; b.Released = 0;
    Step(20);
    if (!BusIdle(&b)) return R_PMIC_STUCK;
    if (!ReadReg(&b, REG_ID, &chip) || !ReadReg(&b, REG_L16, &l16)) { result = R_PMIC_NACK; goto pmic_out; }
    Put(0x20, chip); Put(0x21, l16);
    if (chip != 0x90) { result = R_PMIC_CHIP; goto pmic_out; }

    /* reset low and IRQ input pulled down before the rail (pins_poweron / gfspi_rstpin) */
    Step(30);
    Out(P_RST, FALSE);
    SetCfg(P_RST, CFG_OE);
    SetCfg(P_IRQ, (2u << 6) | PULL_DOWN);

    if ((l16 & ~LDO_EN) != L16_3V3 || !(l16 & LDO_EN)) {
        ldoSet = TRUE;
        if ((l16 & ~LDO_EN) != L16_3V3 && !WriteReg(&b, REG_L16, L16_3V3)) { result = R_PMIC_READBACK; goto rail_out; }
        if (!WriteReg(&b, REG_L16, LDO_EN | L16_3V3)) { result = R_PMIC_READBACK; goto rail_out; }
    }
    if (ReadReg(&b, REG_L16, &v)) Put(0x22, v);
    Line(&b, b.Sda, TRUE); Line(&b, b.Scl, TRUE);

    /* SPI pads as GPIO: CS high, CLK low, MOSI low, MISO input */
    Step(40);
    Out(P_CS, TRUE); SetCfg(P_CS, CFG_OE | DRV_6MA);
    Out(P_CLK, FALSE); SetCfg(P_CLK, CFG_OE | DRV_6MA);
    Out(P_MOSI, FALSE); SetCfg(P_MOSI, CFG_OE | DRV_6MA);
    SetCfg(P_MISO, DRV_6MA | PULL_DOWN);

    SleepMs(11);
    Out(P_RST, TRUE);
    Put(0x30, IrqSamples(5));
    Out(P_RST, FALSE);              /* gw3x_hw_reset(50) */
    SleepMs(3);
    Out(P_RST, TRUE);
    Put(0x31, IrqSamples(30));
    SleepMs(20);
    Put(0x32, In(P_IRQ));

    Step(50);
    for (k = 0; k < 6; k++) {
        static UCHAR id[4];
        ULONG m32;
        if (k == 2) SetCfg(P_MISO, DRV_6MA | PULL_UP);
        if (k == 4) { SetCfg(P_MISO, DRV_6MA | PULL_DOWN); HalfUs = 10; }
        GfRead(0x0000, id, 4);
        m32 = ((ULONG)id[2] << 24) | ((ULONG)id[3] << 16) | ((ULONG)id[0] << 8) | id[1];
        Put(0x40 + k, ((ULONG)id[0] << 24) | ((ULONG)id[1] << 16) | ((ULONG)id[2] << 8) | id[3]);
        Put(0x48 + k, m32 >> 8);
    }
    {
        static UCHAR blk[16];
        HalfUs = 2;
        GfRead(0x0000, blk, 16);
        for (k = 0; k < 4; k++) Put(0x50 + k, ((ULONG)blk[4 * k] << 24) | ((ULONG)blk[4 * k + 1] << 16) | ((ULONG)blk[4 * k + 2] << 8) | blk[4 * k + 3]);
    }
    Put(0x33, In(P_IRQ));
    result = R_NO_ID;
    for (k = 0; k < 6; k++) {
        ULONG m24 = 0;
        ULONG j;
        for (j = 0; j < PairCount; j++) if (Pairs[2 * j] == 0x48 + k) m24 = Pairs[2 * j + 1];
        if (m24 == 0x002507 || m24 == 0x004a0f || m24 == 0x002510 || m24 == 0x002508 || m24 == 0x004a21 || m24 == 0x004a11) { result = R_OK; break; }
    }

    /* restore: SPI pads, reset low, rail */
    Step(60);
    Out(P_CS, TRUE);
    for (i = P_MISO; i <= P_CS; i++) SetCfg(i, saved[i]);
    Out(P_RST, FALSE);
    SleepMs(11);
rail_out:
    if (ldoSet) {
        Step(70);
        if (BusIdle(&b)) Put(0x23, WriteReg(&b, REG_L16, l16));
        if (ReadReg(&b, REG_L16, &v)) Put(0x24, v);
    }
    SetCfg(P_RST, saved[P_RST]);
    SetCfg(P_IRQ, saved[P_IRQ]);
pmic_out:
    Line(&b, b.Sda, TRUE); Line(&b, b.Scl, TRUE);
    SetCfg(P_SDA, saved[P_SDA] & ~CFG_OE);
    SetCfg(P_SCL, saved[P_SCL] & ~CFG_OE);
    for (i = 0; i < NPIN; i++) Put(0x60 + i, Cfg(i));
    Step(80);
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
    UNICODE_STRING name = RTL_CONSTANT_STRING(L"\\Registry\\Machine\\System\\CurrentControlSet\\Services\\Q2qFpBb\\Dump");
    UNICODE_STRING value = RTL_CONSTANT_STRING(L"Regs");
    UNICODE_STRING count_name = RTL_CONSTANT_STRING(L"Count");
    OBJECT_ATTRIBUTES attributes;
    HANDLE key = NULL;
    ULONG i, result = R_MAP, disposition = 0;
    NTSTATUS status;

    UNREFERENCED_PARAMETER(path);
    object->DriverUnload = Unload;
    PairCount = 0;
    Step(1);
    for (i = 0; i < NPIN; i++) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = TLMM_PAGE(Pins[i]);
        Pin[i] = (volatile ULONG *)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
        if (!Pin[i]) break;
    }
    if (i == NPIN) result = Run();
    for (i = 0; i < NPIN; i++) {
        if (Pin[i]) MmUnmapIoSpace((PVOID)Pin[i], 8);
        Pin[i] = NULL;
    }
    Put(0x01, result);
    InitializeObjectAttributes(&attributes, &name, OBJ_CASE_INSENSITIVE | OBJ_KERNEL_HANDLE, NULL, NULL);
    status = ZwCreateKey(&key, KEY_SET_VALUE, &attributes, 0, NULL, REG_OPTION_VOLATILE, &disposition);
    if (NT_SUCCESS(status)) {
        status = ZwSetValueKey(key, &value, 0, REG_BINARY, Pairs, PairCount * 8);
        ZwSetValueKey(key, &count_name, 0, REG_DWORD, &PairCount, sizeof(PairCount));
        ZwClose(key);
    }
    Step(90);
    return status;
}
