/* q2q fold 0.4.0.0 (2026-11-22): GPIO transport of the cover touch (fts9cu59 at 0x49), build flag Q2Q_STM_FOLD_BB.
 * Under Windows the GSI TX channel of SE17 never leaves CHSTATE 5 (ct30-ct44), while the same chip answers on its pads
 * driven as open-drain GPIOs (covbb1: id 53 54 39 36 03). This file replaces the SPB target of the I2C build:
 *   bus A  gpio72 SDA / gpio73 SCL (SE17 pads, pad pull-up), the touch controller
 *   bus B  gpio76 SDA / gpio77 SCL (i2c-gpio of the live DT, external pull-ups), s2mpb02 sub PMIC 0x59: tsp_io = L8
 *          (reg 0x25, 1.8 V) and tsp_avdd = L14 (reg 0x2B, 2.8 V). Same checks as Q2qCoverTouchPowerDxe: chip 0x1D == 0x90,
 *          voltage fields exactly 0x30 / 0x58, only BIT7 is set. Rails this driver enabled are disabled again on close.
 *   gpio34 attn line of the controller (live DT attn_irq: input, no bias, active low): polled so that an idle panel costs
 *          one MMIO read per 8 ms tick instead of a bus transfer. Until the line has been seen asserted, every 4th tick
 *          still reads the event FIFO; afterwards every 64th tick (safety net for a missed edge).
 * All transfers run at PASSIVE_LEVEL from the poll timer or D0 entry/exit, which WDF serializes (WdfTimerStop waits). */
#include "vhidmini.h"

#ifdef Q2Q_STM_FOLD_BB

#define TLMM_PAGE(pin)  (0x0F100000u + 0x1000u * (pin))
#define CFG_OE          0x200u
#define IO_IN           1u
#define HALF_US         2
#define SUB_PMIC        0x59
#define TOUCH_ADDR      0x49
#define REG_ID          0x1D
#define REG_L8          0x25
#define REG_L14         0x2B
#define LDO_EN          0x80
#define PIN_COUNT       5

enum { P_A_SDA, P_A_SCL, P_B_SDA, P_B_SCL, P_ATTN };
static const ULONG Pins[PIN_COUNT] = { 72, 73, 76, 77, 34 };

typedef struct {
    volatile ULONG *Sda, *Scl;
    ULONG Released;
} Q2Q_BUS;

static volatile ULONG *Pin[PIN_COUNT];
static ULONG SavedCfg[PIN_COUNT];
static Q2Q_BUS BusA, BusB;
static UCHAR SavedL8, SavedL14;
static BOOLEAN Set8, Set14, AttnSeen;
static ULONG TicksSinceRead;

/* [0] open step reached, [1] attn-low ticks, [2] safety-net reads, [3] bus errors, [4] rails enabled by this driver,
 * [5] attn level at open, [6] original gpio76 CFG, [7] original gpio34 CFG, [8] controller-ready events (sense on sent
 * again), [9] last failure status, [10..15] bytes 0-3 / 4-7 of the first three frames read after open */
ULONG Q2qBbVals[16];
ULONG Q2qBbTaps[8];
ULONG Q2qBbTapCount;

static VOID SleepMs(ULONG ms)
{
    LARGE_INTEGER t;
    t.QuadPart = -(LONGLONG)ms * 10000;
    KeDelayExecutionThread(KernelMode, FALSE, &t);
}

static VOID Line(const Q2Q_BUS *b, volatile ULONG *cfg, BOOLEAN high)
{
    if (high) {
        WRITE_REGISTER_ULONG((PULONG)cfg, b->Released);
    } else {
        WRITE_REGISTER_ULONG((PULONG)(cfg + 1), 0);
        WRITE_REGISTER_ULONG((PULONG)cfg, b->Released | CFG_OE);
    }
}

static BOOLEAN Get(volatile ULONG *cfg)
{
    return (READ_REGISTER_ULONG((PULONG)(cfg + 1)) & IO_IN) != 0;
}

static BOOLEAN SclHigh(const Q2Q_BUS *b)
{
    ULONG wait;
    Line(b, b->Scl, TRUE);
    for (wait = 0; wait < 1000 && !Get(b->Scl); wait++) KeStallExecutionProcessor(1);
    KeStallExecutionProcessor(HALF_US);
    return Get(b->Scl);
}

static VOID Start(const Q2Q_BUS *b)
{
    Line(b, b->Sda, TRUE);
    KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    Line(b, b->Sda, FALSE);
    KeStallExecutionProcessor(HALF_US);
    Line(b, b->Scl, FALSE);
    KeStallExecutionProcessor(HALF_US);
}

static VOID Stop(const Q2Q_BUS *b)
{
    Line(b, b->Sda, FALSE);
    KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    Line(b, b->Sda, TRUE);
    KeStallExecutionProcessor(HALF_US);
}

static BOOLEAN WriteByte(const Q2Q_BUS *b, UCHAR value)
{
    LONG bit;
    BOOLEAN ack;
    for (bit = 7; bit >= 0; bit--) {
        Line(b, b->Sda, ((value >> bit) & 1) != 0);
        KeStallExecutionProcessor(HALF_US);
        SclHigh(b);
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, TRUE);
    KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    ack = !Get(b->Sda);
    Line(b, b->Scl, FALSE);
    KeStallExecutionProcessor(HALF_US);
    return ack;
}

static UCHAR ReadByte(const Q2Q_BUS *b, BOOLEAN ack)
{
    LONG bit;
    UCHAR value = 0;
    Line(b, b->Sda, TRUE);
    for (bit = 7; bit >= 0; bit--) {
        KeStallExecutionProcessor(HALF_US);
        SclHigh(b);
        value = (UCHAR)((value << 1) | (Get(b->Sda) ? 1 : 0));
        Line(b, b->Scl, FALSE);
    }
    Line(b, b->Sda, !ack);
    KeStallExecutionProcessor(HALF_US);
    SclHigh(b);
    Line(b, b->Scl, FALSE);
    Line(b, b->Sda, TRUE);
    KeStallExecutionProcessor(HALF_US);
    return value;
}

static BOOLEAN BusIdle(const Q2Q_BUS *b)
{
    ULONG clock;
    Line(b, b->Sda, TRUE);
    Line(b, b->Scl, TRUE);
    KeStallExecutionProcessor(HALF_US * 8);
    for (clock = 0; clock < 9 && !Get(b->Sda); clock++) {
        Line(b, b->Scl, FALSE);
        KeStallExecutionProcessor(HALF_US * 2);
        SclHigh(b);
    }
    Stop(b);
    return Get(b->Sda) && Get(b->Scl);
}

static BOOLEAN PmicRead(UCHAR reg, UCHAR *value)
{
    Start(&BusB);
    if (!WriteByte(&BusB, SUB_PMIC << 1) || !WriteByte(&BusB, reg)) { Stop(&BusB); return FALSE; }
    Start(&BusB);
    if (!WriteByte(&BusB, (SUB_PMIC << 1) | 1)) { Stop(&BusB); return FALSE; }
    *value = ReadByte(&BusB, FALSE);
    Stop(&BusB);
    return TRUE;
}

static BOOLEAN PmicWrite(UCHAR reg, UCHAR value)
{
    BOOLEAN ok;
    Start(&BusB);
    ok = WriteByte(&BusB, SUB_PMIC << 1) && WriteByte(&BusB, reg) && WriteByte(&BusB, value);
    Stop(&BusB);
    return ok;
}

VOID Q2qBbClose(VOID)
{
    ULONG i;
    if (!Pin[P_ATTN])
        goto unmap;
    Line(&BusA, BusA.Sda, TRUE);
    Line(&BusA, BusA.Scl, TRUE);
    WRITE_REGISTER_ULONG((PULONG)Pin[P_A_SDA], SavedCfg[P_A_SDA]);
    WRITE_REGISTER_ULONG((PULONG)Pin[P_A_SCL], SavedCfg[P_A_SCL]);
    if (Set14 || Set8) {
        BusIdle(&BusB);
        if (Set14) PmicWrite(REG_L14, SavedL14);
        if (Set14 && Set8) SleepMs(2);
        if (Set8) PmicWrite(REG_L8, SavedL8);
    }
    Set8 = Set14 = FALSE;
    Line(&BusB, BusB.Sda, TRUE);
    Line(&BusB, BusB.Scl, TRUE);
    WRITE_REGISTER_ULONG((PULONG)Pin[P_B_SDA], SavedCfg[P_B_SDA] & ~CFG_OE);
    WRITE_REGISTER_ULONG((PULONG)Pin[P_B_SCL], SavedCfg[P_B_SCL] & ~CFG_OE);
    WRITE_REGISTER_ULONG((PULONG)Pin[P_ATTN], SavedCfg[P_ATTN]);
unmap:
    for (i = 0; i < PIN_COUNT; i++) {
        if (Pin[i]) MmUnmapIoSpace((PVOID)Pin[i], 8);
        Pin[i] = NULL;
    }
}

NTSTATUS Q2qBbOpen(VOID)
{
    UCHAR chip = 0, v = 0;
    ULONG i;

    Set8 = Set14 = AttnSeen = FALSE;
    TicksSinceRead = 0;
    Q2qBbVals[0] = 1;
    for (i = 0; i < PIN_COUNT; i++) {
        PHYSICAL_ADDRESS pa;
        pa.QuadPart = TLMM_PAGE(Pins[i]);
        Pin[i] = (volatile ULONG *)MmMapIoSpaceEx(pa, 8, PAGE_READWRITE | PAGE_NOCACHE);
        if (!Pin[i]) {
            Q2qBbClose();
            return STATUS_INSUFFICIENT_RESOURCES;
        }
    }
    for (i = 0; i < PIN_COUNT; i++) SavedCfg[i] = READ_REGISTER_ULONG((PULONG)Pin[i]);
    Q2qBbVals[6] = SavedCfg[P_B_SDA];
    Q2qBbVals[7] = SavedCfg[P_ATTN];
    Q2qBbVals[0] = 2;
    /* gate: bus B and the attn line are plain GPIOs; the touch pads are GPIO or the qup17 function */
    if (((SavedCfg[P_B_SDA] >> 2) & 0xF) || ((SavedCfg[P_B_SCL] >> 2) & 0xF) || ((SavedCfg[P_ATTN] >> 2) & 0xF) ||
        ((SavedCfg[P_A_SDA] >> 2) & 0xF) > 1 || ((SavedCfg[P_A_SCL] >> 2) & 0xF) > 1) {
        for (i = 0; i < PIN_COUNT; i++) {
            MmUnmapIoSpace((PVOID)Pin[i], 8);
            Pin[i] = NULL;
        }
        return STATUS_DEVICE_CONFIGURATION_ERROR;
    }
    BusA.Sda = Pin[P_A_SDA]; BusA.Scl = Pin[P_A_SCL]; BusA.Released = 3;   /* function 0, input, pull-up */
    BusB.Sda = Pin[P_B_SDA]; BusB.Scl = Pin[P_B_SCL]; BusB.Released = 0;   /* external pull-ups */
    WRITE_REGISTER_ULONG((PULONG)Pin[P_ATTN], 0);                          /* function 0, input, no bias */

    Q2qBbVals[0] = 3;
    if (!BusIdle(&BusB) || !PmicRead(REG_ID, &chip) || chip != 0x90 || !PmicRead(REG_L8, &SavedL8) || !PmicRead(REG_L14, &SavedL14) ||
        (SavedL8 & ~LDO_EN) != 0x30 || (SavedL14 & ~LDO_EN) != 0x58)
        goto failed;
    Q2qBbVals[0] = 4;
    if (!(SavedL8 & LDO_EN)) {
        Set8 = TRUE;
        if (!PmicWrite(REG_L8, (UCHAR)(SavedL8 | LDO_EN)))
            goto failed;
        SleepMs(2);
    }
    if (!(SavedL14 & LDO_EN)) {
        Set14 = TRUE;
        if (!PmicWrite(REG_L14, (UCHAR)(SavedL14 | LDO_EN)))
            goto failed;
        SleepMs(10);
    }
    if (!PmicRead(REG_L8, &v) || v != (SavedL8 | LDO_EN) || !PmicRead(REG_L14, &v) || v != (SavedL14 | LDO_EN))
        goto failed;
    Q2qBbVals[4] = (Set8 ? 1u : 0u) | (Set14 ? 2u : 0u);
    Q2qBbVals[0] = 5;
    if (Set8 || Set14)
        SleepMs(300);   /* controller boot after power-on (covbb1: ACK on the first attempt after 300 ms) */
    if (!BusIdle(&BusA))
        goto failed;
    Q2qBbVals[5] = Get(Pin[P_ATTN]);
    Q2qBbVals[0] = 6;
    return STATUS_SUCCESS;
failed:
    Q2qBbClose();
    return STATUS_DEVICE_HARDWARE_ERROR;
}

NTSTATUS Q2qBbWriteRead(const UCHAR *tx, ULONG tx_length, UCHAR *rx, ULONG rx_length)
{
    ULONG i;
    if (!Pin[P_ATTN] || !tx || !tx_length)
        return STATUS_INVALID_DEVICE_STATE;
    Start(&BusA);
    if (!WriteByte(&BusA, TOUCH_ADDR << 1))
        goto nack;
    for (i = 0; i < tx_length; i++) {
        if (!WriteByte(&BusA, tx[i]))
            goto nack;
    }
    if (rx && rx_length) {
        Start(&BusA);
        if (!WriteByte(&BusA, (TOUCH_ADDR << 1) | 1))
            goto nack;
        for (i = 0; i < rx_length; i++) rx[i] = ReadByte(&BusA, i + 1 < rx_length);
    }
    Stop(&BusA);
    return STATUS_SUCCESS;
nack:
    Stop(&BusA);
    Q2qBbVals[3]++;
    return STATUS_DEVICE_DATA_ERROR;
}

BOOLEAN Q2qBbShouldRead(VOID)
{
    if (!Pin[P_ATTN])
        return TRUE;
    if (!Get(Pin[P_ATTN])) {
        AttnSeen = TRUE;
        TicksSinceRead = 0;
        Q2qBbVals[1]++;
        return TRUE;
    }
    if (++TicksSinceRead >= (AttnSeen ? 64u : 4u)) {
        TicksSinceRead = 0;
        Q2qBbVals[2]++;
        return TRUE;
    }
    return FALSE;
}

#endif /* Q2Q_STM_FOLD_BB */
